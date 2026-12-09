#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "simulation/state.hpp"

namespace ase {

inline constexpr std::uint32_t kSnapshotVersion = 21;
// Version 19 differs only by the modern economy block at the end of the modern state, which a reader may find missing;
// version 20 only by the weather block, which is present only when the config turns weather on.
inline constexpr std::uint32_t kOldestReadableSnapshot = 19;

struct SnapshotInfo {
    std::uint32_t version = 0;
    Tick tick = 0;
    std::size_t bytes = 0;
    double ms = 0;
};

// Atomic: written to a temp file, previous snapshot kept as .bak, then renamed into place.
SnapshotInfo save_snapshot(const WorldState& s, const std::filesystem::path& path);
// Throws on missing file, bad magic, version mismatch or checksum failure. Pending decisions are not
// stored: agents that were waiting re-request a decision after restore.
SnapshotInfo load_snapshot(WorldState& s, const std::filesystem::path& path);

// Hash of the semantic state (no padding, no derived caches); equal hashes = same universe.
std::uint64_t state_hash(const WorldState& s);

std::uint32_t crc32(const void* data, std::size_t n, std::uint32_t crc = 0);

}  // namespace ase
