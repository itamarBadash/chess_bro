#pragma once

#include "uci.h"

#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

namespace cb {

enum class Result { WhiteWins, Draw, BlackWins };

// The result if the rules of chess end the game here. `earlierKeys` are the fingerprints of its earlier positions.
std::optional<Result> resultByRules(const Position& pos, const std::vector<std::uint64_t>& earlierKeys);

// The result if the scores so far end the game. They are from White's side, one for each half-move that was searched,
// and at least one. The first one belongs to half-move `first`, counted from 0 at the start position.
std::optional<Result> resultByScores(const std::vector<int>& scores, int first);

struct DatagenSettings {
    std::uint64_t seed;
    std::uint64_t positions;  // at least this many: the game that reaches it is finished
    std::uint64_t nodes;      // for each search
};

// Plays games against itself and writes the positions with their scores and results. Clears the table before each game.
// Returns false, after saying why, if something could not be written.
bool datagen(std::ostream& data, const DatagenSettings& settings, Table& table, Output& out);
// The same, to a new file. Refuses one that exists.
bool datagen(const std::string& file, const DatagenSettings& settings, Table& table, Output& out);

}  // namespace cb
