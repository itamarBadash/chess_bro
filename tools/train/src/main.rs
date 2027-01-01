// Trains one net from converted and shuffled data. Run it from the repo root, so that checkpoints/ is made there:
//     cargo run --release --manifest-path tools/train/Cargo.toml -- r1 data/r1/shuffled.data
// Based on Bullet's example simple.rs. The settings are explained in docs/LOW_LEVEL_DESIGN.md, section 15.
//
// Rust for a C++ reader: `let` makes a const variable and `let mut` a normal one. `|a, b| ...` is a lambda. A name
// with `!` is a macro. A block's last line without `;` is its return value.

use bullet_lib::{
    game::inputs::Chess768,
    nn::optimiser::AdamW,
    trainer::{
        save::SavedFormat,
        schedule::{TrainingSchedule, TrainingSteps, lr::StepLR, wdl::ConstantWDL},
        settings::LocalSettings,
    },
    value::{ValueTrainerBuilder, loader::DirectSequentialDataLoader},
};
use std::{path::Path, process::exit};

const SUPERBATCHES: usize = 40;
const SCALE: f32 = 400.0; // a score of 400 centipawns counts as a 73% winning chance

// The first 10 positions of src/bench.cpp.
const REFERENCE_POSITIONS: [&str; 10] = [
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
    "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
    "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
    "r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3",
    "rnbqkb1r/pp2pppp/3p1n2/8/3NP3/2N5/PPP2PPP/R1BQKB1R b KQkq - 2 5",
    "4rrk1/pp3ppp/2p5/3q4/3P4/2P2Q2/PP3PPP/4RRK1 w - - 0 20",
    "2rq1rk1/pb1nbppp/1p2pn2/2pp4/2PP4/1PN1PN2/PB2BPPP/2RQ1RK1 w - - 0 11",
];

fn main() {
    let args: Vec<String> = std::env::args().collect(); // args[0] is the program, as in C++
    if args.len() < 3 || args[1].contains('/') {
        eprintln!("usage: train NAME DATA_FILE [more files], for example: train r1 data/r1/shuffled.data");
        exit(1);
    }
    let name = &args[1];
    let files: Vec<&str> = args[2..].iter().map(|file| file.as_str()).collect();

    for file in &files {
        if !Path::new(file).is_file() {
            eprintln!("train: no such file: {file}");
            exit(1);
        }
    }
    // Bullet saves to checkpoints/NAME-SUPERBATCH and would overwrite a net that is already there.
    for superbatch in 1..=SUPERBATCHES {
        let folder = format!("checkpoints/{name}-{superbatch}");
        if Path::new(&folder).exists() {
            eprintln!("train: {folder} already exists. Choose another name, or delete it first");
            exit(1);
        }
    }

    let mut trainer = ValueTrainerBuilder::default()
        // Look at each position from both sides.
        .dual_perspective()
        // The rule that adjusts the weights. Its defaults keep every weight within 1.98, so our maths cannot overflow.
        .optimiser(AdamW)
        // The 768 yes-or-no inputs: ours or theirs (seen from the side that looks), piece type and square.
        .inputs(Chess768)
        // What goes into quantised.bin, in the order of `struct Network`: each weight times a scale, in 16 bits.
        .save_format(&[
            SavedFormat::id("l0w").round().quantise::<i16>(255),      // inputWeights
            SavedFormat::id("l0b").round().quantise::<i16>(255),      // inputBias
            SavedFormat::id("l1w").round().quantise::<i16>(64),       // outputWeights
            SavedFormat::id("l1b").round().quantise::<i16>(255 * 64), // outputBias
        ])
        // The error to make small: (the net's winning chance - target) squared. sigmoid turns an output into a chance.
        .loss_fn(|output, target| output.sigmoid().squared_error(target))
        // The net: 768 inputs -> 128 totals for each side -> 1 output. An affine layer is weights and a bias.
        .build(|builder, our_inputs, their_inputs| {
            let l0 = builder.new_affine("l0", 768, 128);
            let l1 = builder.new_affine("l1", 256, 1);
            // screlu limits a total to 0..1, then squares it.
            let ours = l0.forward(our_inputs).screlu();
            let theirs = l0.forward(their_inputs).screlu();
            l1.forward(ours.concat(theirs))
        });

    let schedule = TrainingSchedule {
        net_id: name.clone(),
        eval_scale: SCALE,
        steps: TrainingSteps {
            batch_size: 16_384,            // positions looked at before each change of the weights
            batches_per_superbatch: 6_104, // so one superbatch is about 100 million positions
            start_superbatch: 1,
            end_superbatch: SUPERBATCHES,
        },
        // The target is 75% game result and 25% search score.
        wdl_scheduler: ConstantWDL { value: 0.75 },
        // How far each batch moves the weights: 0.001, and ten times less after every 18 superbatches.
        lr_scheduler: StepLR { start: 0.001, gamma: 0.1, step: 18 },
        save_rate: 10, // superbatches between saves. The last one is always saved
    };
    let settings = LocalSettings {
        threads: 4,     // for reading data. The graphics card does the training
        test_set: None, // Bullet does not support one yet
        output_directory: "checkpoints",
        batch_queue_size: 64, // must be given, but Bullet does not use it
    };
    trainer.run(&schedule, &settings, &DirectSequentialDataLoader::new(&files));

    // For nets/reference.txt: what the trained net says, in centipawns, from the side to move.
    for fen in REFERENCE_POSITIONS {
        let score = (SCALE * trainer.eval(fen)).round() as i32;
        println!("{fen} | {score}");
    }
}
