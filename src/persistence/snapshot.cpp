#include "persistence/snapshot.hpp"

#include <array>
#include <bit>
#include <chrono>
#include <cstring>
#include <deque>
#include <fstream>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include <nlohmann/json.hpp>

namespace ase {

namespace {

constexpr char kMagic[8] = {'A', 'S', 'E', 'S', 'N', 'A', 'P', '1'};

class Writer {
public:
    template <typename T>
    void pod(const T& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        auto p = reinterpret_cast<const char*>(&v);
        buf_.insert(buf_.end(), p, p + sizeof(T));
    }
    template <typename T>
    void pods(const std::vector<T>& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        pod<std::uint64_t>(v.size());
        auto p = reinterpret_cast<const char*>(v.data());
        buf_.insert(buf_.end(), p, p + v.size() * sizeof(T));
    }
    void str(const std::string& s) {
        pod<std::uint64_t>(s.size());
        buf_.insert(buf_.end(), s.begin(), s.end());
    }
    std::vector<char>& data() { return buf_; }

private:
    std::vector<char> buf_;
};

class Reader {
public:
    Reader(const char* p, std::size_t n) : p_(p), end_(p + n) {}
    template <typename T>
    T pod() {
        static_assert(std::is_trivially_copyable_v<T>);
        need(sizeof(T));
        T v;
        std::memcpy(&v, p_, sizeof(T));
        p_ += sizeof(T);
        return v;
    }
    template <typename T>
    void pods(std::vector<T>& v) {
        auto n = pod<std::uint64_t>();
        if (n > (1ull << 32)) throw std::runtime_error("snapshot: implausible vector size");
        need(n * sizeof(T));
        v.resize(n);
        std::memcpy(v.data(), p_, n * sizeof(T));
        p_ += n * sizeof(T);
    }
    std::string str() {
        auto n = pod<std::uint64_t>();
        need(n);
        std::string s(p_, p_ + n);
        p_ += n;
        return s;
    }

private:
    void need(std::size_t n) const {
        if (static_cast<std::size_t>(end_ - p_) < n) throw std::runtime_error("snapshot: truncated");
    }
    const char* p_;
    const char* end_;
};

void write_decision(Writer& w, const Decision& d) {
    w.pod(d.action);
    w.pod(d.target);
    w.pod(d.has_place);
    w.pod(d.place);
    w.pod(d.resource);
    w.pod(d.amount);
    w.pod(d.offer_resource);
    w.pod(d.offer_amount);
    w.pod(d.request_resource);
    w.pod(d.request_amount);
    w.pod(d.group);
    w.pod(d.purpose);
    w.pod(d.build_kind);
    w.pod(d.item);
    w.pod(d.law);
    w.pod(d.law_value);
    w.pod(d.ballot);
    w.pod(d.source);
    w.str(d.reason);
}

Decision read_decision(Reader& r) {
    Decision d;
    d.action = r.pod<ActionType>();
    d.target = r.pod<AgentId>();
    d.has_place = r.pod<bool>();
    d.place = r.pod<Vec2i>();
    d.resource = r.pod<Resource>();
    d.amount = r.pod<std::uint16_t>();
    d.offer_resource = r.pod<Resource>();
    d.offer_amount = r.pod<std::uint16_t>();
    d.request_resource = r.pod<Resource>();
    d.request_amount = r.pod<std::uint16_t>();
    d.group = r.pod<GroupId>();
    d.purpose = r.pod<GroupPurpose>();
    d.build_kind = r.pod<BuildingKind>();
    d.item = r.pod<std::uint8_t>();
    d.law = r.pod<std::uint8_t>();
    d.law_value = r.pod<std::int16_t>();
    d.ballot = r.pod<std::int8_t>();
    d.source = r.pod<DecisionSource>();
    d.reason = r.str();
    return d;
}

void write_action(Writer& w, const ActionState& a) {
    w.pod(a.type);
    w.pod(a.phase);
    w.pod(a.target);
    w.pod(a.dest);
    w.pod(a.resource);
    w.pod(a.amount);
    w.pod(a.ticks_left);
    w.pod(a.proposal);
    w.pod(a.started);
    write_decision(w, a.decision);
}

ActionState read_action(Reader& r) {
    ActionState a;
    a.type = r.pod<ActionType>();
    a.phase = r.pod<ActionPhase>();
    a.target = r.pod<AgentId>();
    a.dest = r.pod<Vec2i>();
    a.resource = r.pod<Resource>();
    a.amount = r.pod<std::uint16_t>();
    a.ticks_left = r.pod<std::uint16_t>();
    a.proposal = r.pod<std::uint32_t>();
    a.started = r.pod<Tick>();
    a.decision = read_decision(r);
    return a;
}

template <typename T>
void write_deque(Writer& w, const std::deque<T>& d) {
    w.pods(std::vector<T>(d.begin(), d.end()));
}

template <typename T>
void read_deque(Reader& r, std::deque<T>& d) {
    std::vector<T> v;
    r.pods(v);
    d.assign(v.begin(), v.end());
}

void write_mind(Writer& w, const WorldState& s) {
    const auto& p = s.pop;
    w.pods(p.genome);
    w.pods(p.motives);
    for (const auto& h : p.motive_history) write_deque(w, h);
    const auto& b = s.brain;
    w.pod<std::uint64_t>(b.size());
    w.pod<std::uint64_t>(b.hidden());
    w.pod<std::uint64_t>(b.replay_capacity());
    w.pods(b.arena());
    w.pods(b.all_stats());
    w.pods(b.all_pending());
    w.pods(b.replay_arena());
    w.pods(b.replay_count());
    w.pods(b.replay_head());
    for (const auto& h : b.history()) write_deque(w, h);
}

void read_mind(Reader& r, WorldState& s) {
    auto& p = s.pop;
    r.pods(p.genome);
    r.pods(p.motives);
    p.motive_history.resize(p.alive.size());
    for (auto& h : p.motive_history) read_deque(r, h);
    if (p.genome.size() != p.alive.size() || p.motives.size() != p.alive.size())
        throw std::runtime_error("snapshot: mind state does not match the population");
    auto& b = s.brain;
    b = BrainSystem{};
    const auto agents = r.pod<std::uint64_t>();
    const auto hidden = r.pod<std::uint64_t>();
    const auto replay = r.pod<std::uint64_t>();
    if (agents == 0) {
        r.pods(b.arena());
        r.pods(b.all_stats());
        r.pods(b.all_pending());
        r.pods(b.replay_arena());
        r.pods(b.replay_count());
        r.pods(b.replay_head());
        return;
    }
    b.configure(static_cast<int>(hidden), static_cast<int>(replay), s.cfg.brain.action_heads);
    b.resize(agents);
    r.pods(b.arena());
    r.pods(b.all_stats());
    r.pods(b.all_pending());
    r.pods(b.replay_arena());
    r.pods(b.replay_count());
    r.pods(b.replay_head());
    if (b.arena().size() != agents * b.params_per_agent() || b.all_stats().size() != agents)
        throw std::runtime_error("snapshot: brain arena does not match its configuration");
    for (auto& h : b.history()) read_deque(r, h);
}

std::vector<char> serialize(const WorldState& s) {
    Writer w;
    w.str(config_to_json(s.cfg).dump());
    w.pod(s.world.clock.tick);
    w.pod(s.world.width());
    w.pod(s.world.height());
    w.pods(s.world.tiles());
    w.pods(s.world.buildings());
    w.pod(s.world.plaza());
    if (s.cfg.weather.enabled) w.pod(s.world.weather);

    const auto& p = s.pop;
    w.pods(p.alive);
    w.pods(p.pos);
    w.pods(p.needs);
    w.pods(p.health);
    w.pods(p.emotions);
    w.pods(p.personality);
    w.pods(p.inventory);
    w.pods(p.skills);
    w.pods(p.home);
    w.pods(p.flat);
    w.pods(p.age_years);
    w.pods(p.pending_trigger);
    w.pods(p.last_decision);
    w.pods(p.messages_today);
    w.pods(p.died_at);
    w.pods(p.left_at);
    w.pods(p.sex);
    w.pods(p.attraction);
    w.pods(p.partner);
    w.pods(p.mother);
    w.pods(p.father);
    w.pods(p.born_at);
    w.pods(p.pregnant_since);
    for (std::size_t a = 0; a < p.size(); ++a) {
        // A decision in flight is not persisted; the agent restarts idle and asks again.
        write_action(w, p.awaiting[a] ? ActionState{} : p.action[a]);
        w.str(p.names[a]);
        w.pod<std::uint64_t>(p.traces[a].size());
        for (const auto& t : p.traces[a]) {
            w.pod(t.tick);
            w.pod(t.source);
            w.str(t.action);
            w.str(t.reason);
            w.str(t.outcome);
        }
        w.pods(p.awaiting[a] ? std::vector<Vec2i>{} : p.path[a]);
    }
    write_mind(w, s);
    w.str(psyche_to_blob(s.psyche));
    w.str(modern_to_blob(s.modern));

    const auto& mem = s.memory.all();
    w.pod<std::uint64_t>(mem.size());
    for (const auto& m : mem) {
        w.pods(m.episodic);
        w.pods(m.places);
        w.pod(m.strategy);
    }

    const auto& adj = s.social.all();
    w.pod<std::uint64_t>(adj.size());
    for (const auto& e : adj) w.pods(e);

    const auto& groups = s.groups.all();
    w.pod<std::uint64_t>(groups.size());
    for (const auto& g : groups) {
        w.pod(g.id);
        w.str(g.name);
        w.pod(g.purpose);
        w.pod(g.founder);
        w.pods(g.members);
        w.pod(g.formed);
        w.pod(g.active);
        w.pod(g.total_joins);
    }
    const auto& membership = s.groups.membership();
    w.pod<std::uint64_t>(membership.size());
    for (const auto& m : membership) w.pods(m);

    w.pods(s.proposals.all());
    w.pod(s.proposals.next_id());
    w.pod(s.ledger);
    w.pod(s.counters);
    w.pods(s.commons_balance);
    w.pod(s.rng.state());
    w.pod(s.rng.inc());
    return std::move(w.data());
}

void deserialize(WorldState& s, const char* data, std::size_t n, std::uint32_t version) {
    Reader r(data, n);
    s.cfg = config_from_json(nlohmann::json::parse(r.str()));
    if (version < 21) s.cfg.weather.enabled = false;  // saved before the world had weather
    Tick tick = r.pod<Tick>();
    int width = r.pod<int>(), height = r.pod<int>();
    s.world = World(width, height);
    s.world.clock.tick = tick;
    r.pods(s.world.tiles());
    r.pods(s.world.buildings());
    s.world.reindex();
    s.world.set_plaza(r.pod<Vec2i>());
    if (s.cfg.weather.enabled) s.world.weather = r.pod<Weather>();

    auto& p = s.pop;
    p = Population{};
    r.pods(p.alive);
    r.pods(p.pos);
    r.pods(p.needs);
    r.pods(p.health);
    r.pods(p.emotions);
    r.pods(p.personality);
    r.pods(p.inventory);
    r.pods(p.skills);
    r.pods(p.home);
    r.pods(p.flat);
    r.pods(p.age_years);
    r.pods(p.pending_trigger);
    r.pods(p.last_decision);
    r.pods(p.messages_today);
    r.pods(p.died_at);
    r.pods(p.left_at);
    r.pods(p.sex);
    r.pods(p.attraction);
    r.pods(p.partner);
    r.pods(p.mother);
    r.pods(p.father);
    r.pods(p.born_at);
    r.pods(p.pregnant_since);
    const std::size_t count = p.alive.size();
    p.action.resize(count);
    p.awaiting.assign(count, 0);
    p.names.resize(count);
    p.traces.resize(count);
    p.path.resize(count);
    for (std::size_t a = 0; a < count; ++a) {
        p.action[a] = read_action(r);
        p.names[a] = r.str();
        auto nt = r.pod<std::uint64_t>();
        for (std::uint64_t i = 0; i < nt; ++i) {
            DecisionTrace t;
            t.tick = r.pod<Tick>();
            t.source = r.pod<DecisionSource>();
            t.action = r.str();
            t.reason = r.str();
            t.outcome = r.str();
            p.traces[a].push_back(std::move(t));
        }
        r.pods(p.path[a]);
    }
    read_mind(r, s);
    psyche_from_blob(r.str(), s.psyche);
    modern_from_blob(r.str(), s.modern);

    auto nm = r.pod<std::uint64_t>();
    s.memory.resize(nm);
    for (auto& m : s.memory.all()) {
        r.pods(m.episodic);
        r.pods(m.places);
        m.strategy = r.pod<decltype(m.strategy)>();
    }

    auto ns = r.pod<std::uint64_t>();
    s.social.resize(ns);
    for (auto& e : s.social.all()) r.pods(e);

    auto ng = r.pod<std::uint64_t>();
    s.groups = GroupRegistry{};
    auto& groups = s.groups.all();
    groups.resize(ng);
    for (auto& g : groups) {
        g.id = r.pod<GroupId>();
        g.name = r.str();
        g.purpose = r.pod<GroupPurpose>();
        g.founder = r.pod<AgentId>();
        r.pods(g.members);
        g.formed = r.pod<Tick>();
        g.active = r.pod<bool>();
        g.total_joins = r.pod<std::uint32_t>();
    }
    auto nmem = r.pod<std::uint64_t>();
    s.groups.membership().resize(nmem);
    for (auto& m : s.groups.membership()) r.pods(m);

    r.pods(s.proposals.all());
    s.proposals.set_next_id(r.pod<std::uint32_t>());
    s.ledger = r.pod<ResourceLedger>();
    s.counters = r.pod<Counters>();
    r.pods(s.commons_balance);
    auto st = r.pod<std::uint64_t>();
    auto inc = r.pod<std::uint64_t>();
    s.rng.restore(st, inc);

    if (s.memory.size() != count || s.social.all().size() != count || s.groups.membership().size() != count)
        throw std::runtime_error("snapshot: inconsistent agent counts");
    if (p.flat.size() != count) throw std::runtime_error("snapshot: inconsistent agent counts");
    for (std::size_t a = 0; a < count; ++a) {
        const Building* home = s.world.building(p.home[a]);
        if (p.flat[a] != 0 && (!home || p.flat[a] >= row_of(home->kind).flats))
            throw std::runtime_error("snapshot: a person lives in a flat their home does not have");
    }
    for (const Lease& l : s.modern.leases) {
        const Building* block = s.world.building(l.building);
        if (!block || l.flat >= row_of(block->kind).flats) throw std::runtime_error("snapshot: a lease names a flat no building has");
    }
    if (s.modern.commerce.people.size() > count) throw std::runtime_error("snapshot: goods held by more people than the village has");
    if (!modern_goods_ok(s)) throw std::runtime_error("snapshot: the goods ledger does not balance");
    s.grid.reset(width, height, 8);
    s.grid.rebuild(p.pos, p.alive);
}

class Hasher {
public:
    void add(std::uint64_t v) {
        h_ ^= v + 0x9E3779B97F4A7C15ull + (h_ << 6) + (h_ >> 2);
    }
    void addf(float f) { add(std::bit_cast<std::uint32_t>(f)); }
    std::uint64_t value() const { return h_; }

private:
    std::uint64_t h_ = 0xCBF29CE484222325ull;
};

}  // namespace

std::uint32_t crc32(const void* data, std::size_t n, std::uint32_t crc) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    auto p = static_cast<const unsigned char*>(data);
    for (std::size_t i = 0; i < n; ++i) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

SnapshotInfo save_snapshot(const WorldState& s, const std::filesystem::path& path) {
    auto t0 = std::chrono::steady_clock::now();
    std::vector<char> payload = serialize(s);
    std::uint32_t crc = crc32(payload.data(), payload.size());
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) throw std::runtime_error("cannot write " + tmp.string());
        f.write(kMagic, sizeof(kMagic));
        std::uint32_t version = kSnapshotVersion;
        std::uint64_t size = payload.size();
        f.write(reinterpret_cast<const char*>(&version), sizeof(version));
        f.write(reinterpret_cast<const char*>(&size), sizeof(size));
        f.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        f.write(reinterpret_cast<const char*>(&crc), sizeof(crc));
        f.flush();
        if (!f) throw std::runtime_error("write failed: " + tmp.string());
    }
    std::error_code ec;
    if (std::filesystem::exists(path)) {
        auto bak = path;
        bak += ".bak";
        std::filesystem::rename(path, bak, ec);
    }
    std::filesystem::rename(tmp, path);
    SnapshotInfo info;
    info.version = kSnapshotVersion;
    info.tick = s.now();
    info.bytes = payload.size() + sizeof(kMagic) + 16;
    info.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return info;
}

SnapshotInfo load_snapshot(WorldState& s, const std::filesystem::path& path) {
    auto t0 = std::chrono::steady_clock::now();
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open snapshot " + path.string());
    char magic[8];
    std::uint32_t version = 0;
    std::uint64_t size = 0;
    f.read(magic, sizeof(magic));
    f.read(reinterpret_cast<char*>(&version), sizeof(version));
    f.read(reinterpret_cast<char*>(&size), sizeof(size));
    if (!f || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0) throw std::runtime_error("not a snapshot file");
    if (version > kSnapshotVersion || version < kOldestReadableSnapshot)
        throw std::runtime_error("unsupported snapshot version " + std::to_string(version));
    if (size > (1ull << 36)) throw std::runtime_error("snapshot: implausible size");
    std::vector<char> payload(size);
    f.read(payload.data(), static_cast<std::streamsize>(size));
    std::uint32_t crc = 0;
    f.read(reinterpret_cast<char*>(&crc), sizeof(crc));
    if (!f) throw std::runtime_error("snapshot truncated");
    if (crc32(payload.data(), payload.size()) != crc) throw std::runtime_error("snapshot checksum mismatch");
    deserialize(s, payload.data(), payload.size(), version);
    SnapshotInfo info;
    info.version = version;
    info.tick = s.now();
    info.bytes = size;
    info.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return info;
}

std::uint64_t state_hash(const WorldState& s) {
    Hasher h;
    h.add(s.now());
    for (const auto& t : s.world.tiles())
        h.add((static_cast<std::uint64_t>(t.road) << 56) | (static_cast<std::uint64_t>(t.wear) << 40) |
              (static_cast<std::uint64_t>(t.terrain) << 32) | t.amount);
    for (const auto& b : s.world.buildings()) {
        h.add(static_cast<std::uint64_t>(b.kind));
        h.add((static_cast<std::uint64_t>(b.complete) << 32) | b.labour);
        for (auto v : b.delivered) h.add(v);
        h.add((static_cast<std::uint64_t>(static_cast<std::uint16_t>(b.pos.x)) << 16) | static_cast<std::uint16_t>(b.pos.y));
        for (auto v : b.storage) h.add(v);
    }
    const auto& p = s.pop;
    for (std::size_t a = 0; a < p.size(); ++a) {
        h.add(p.alive[a]);
        h.add((static_cast<std::uint64_t>(static_cast<std::uint16_t>(p.pos[a].x)) << 16) | static_cast<std::uint16_t>(p.pos[a].y));
        h.addf(p.needs[a].hunger);
        h.addf(p.needs[a].thirst);
        h.addf(p.needs[a].fatigue);
        h.addf(p.needs[a].loneliness);
        h.addf(p.health[a]);
        for (auto v : p.inventory[a]) h.add(v);
        h.add(static_cast<std::uint64_t>(p.action[a].type));
        h.add(p.home[a]);
        if (p.flat[a] != 0) h.add(p.flat[a]);  // folded only when set, so worlds without flats keep their hash
        h.add(static_cast<std::uint64_t>(p.sex[a]));
        h.add(static_cast<std::uint64_t>(p.attraction[a]));
        if (p.left_at[a] != kNever) h.add(p.left_at[a]);
        h.add(p.partner[a]);
        h.add(p.pregnant_since[a]);
        h.addf(p.age_years[a]);
        for (const auto& r : s.social.of(static_cast<AgentId>(a))) {
            h.add(r.other);
            h.addf(r.trust);
            h.addf(r.affinity);
        }
        const auto& m = s.memory.of(static_cast<AgentId>(a));
        h.add(m.episodic.size());
        h.add(m.places.size());
    }
    for (const auto& g : s.groups.all()) {
        h.add(g.members.size());
        h.add(g.active);
    }
    for (const auto& m : p.motives)
        for (float w : m.weight) h.addf(w);
    for (float w : s.brain.arena()) h.addf(w);
    if (s.psyche.active()) h.add(psyche_hash(s));
    if (s.modern.active()) h.add(modern_hash(s.modern));
    if (s.cfg.weather.enabled) {
        h.add(static_cast<std::uint64_t>(s.world.weather.sky));
        h.add(s.world.weather.next_spell);
        h.add(s.world.weather.chills);
    }
    h.add(s.rng.state());
    return h.value();
}

}  // namespace ase
