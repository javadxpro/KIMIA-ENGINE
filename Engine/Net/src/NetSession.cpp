#include <kimia/NetSession.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace kimia::net {
namespace {

void push32(std::vector<u8>& out, u32 value) {
  out.push_back(static_cast<u8>(value & 0xFFU));
  out.push_back(static_cast<u8>((value >> 8U) & 0xFFU));
  out.push_back(static_cast<u8>((value >> 16U) & 0xFFU));
  out.push_back(static_cast<u8>((value >> 24U) & 0xFFU));
}

void push64(std::vector<u8>& out, u64 value) {
  for (u32 shift = 0; shift < 64; shift += 8) {
    out.push_back(static_cast<u8>((value >> shift) & 0xFFU));
  }
}

u32 read32(const u8* p) {
  return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8U) | (static_cast<u32>(p[2]) << 16U) |
         (static_cast<u32>(p[3]) << 24U);
}

u64 read64(const u8* p) {
  u64 value = 0;
  for (u32 shift = 0; shift < 64; shift += 8) {
    value |= static_cast<u64>(p[shift / 8U]) << shift;
  }
  return value;
}

u64 fnv1a(u64 hash, const u8* data, usize size) {
  for (usize i = 0; i < size; ++i) {
    hash ^= static_cast<u64>(data[i]);
    hash *= 1099511628211ULL;
  }
  return hash;
}

i8 quantizeAxis(f32 value) {
  const f32 clamped = std::isfinite(value) ? std::clamp(value, -1.0F, 1.0F) : 0.0F;
  return static_cast<i8>(std::lround(clamped * 127.0F));
}

}  // namespace

std::vector<u8> encodeInput(const PlayerInput& input) {
  return {static_cast<u8>(quantizeAxis(input.moveX)), static_cast<u8>(quantizeAxis(input.moveY)),
          input.buttons};
}

bool decodeInput(const u8* data, usize size, PlayerInput& out) {
  if (data == nullptr || size < 3U) return false;
  out.moveX = std::max(-1.0F, static_cast<f32>(static_cast<i8>(data[0])) / 127.0F);
  out.moveY = std::max(-1.0F, static_cast<f32>(static_cast<i8>(data[1])) / 127.0F);
  out.buttons = data[2];
  return true;
}

PlayerInput quantizeInput(const PlayerInput& input) {
  const std::vector<u8> encoded = encodeInput(input);
  PlayerInput out;
  decodeInput(encoded.data(), encoded.size(), out);
  return out;
}

NetSession::NetSession(const NetSessionConfig& config) : config_(config) {
  host_ = config_.role == SessionRole::Host;
  if (config_.seatCount == 0U) config_.seatCount = 1U;
  if (config_.seat >= config_.seatCount) config_.seat = 0U;
  if (config_.botTakeoverTicks == 0U) config_.botTakeoverTicks = 1U;
  // The local human's seat can never be a bot seat; bots are the other kids.
  std::vector<u8> bots;
  for (u8 seat : config_.botSeats) {
    if (seat >= config_.seatCount || seat == config_.seat) continue;
    if (std::find(bots.begin(), bots.end(), seat) == bots.end()) bots.push_back(seat);
  }
  config_.botSeats = std::move(bots);
  execTick_ = config_.firstTick;
  lastInput_.assign(config_.seatCount, PlayerInput{});
  lastInputTick_.assign(config_.seatCount, config_.firstTick);
  hasInput_.assign(config_.seatCount, false);
}

bool NetSession::isBotSeat(u8 seat) const {
  return std::find(config_.botSeats.begin(), config_.botSeats.end(), seat) != config_.botSeats.end();
}

void NetSession::assemble(u32 tick, TickFrame& out, std::vector<u8>& body) const {
  out.tick = tick;
  out.players.assign(config_.seatCount, PlayerTick{});
  body.clear();
  body.push_back(static_cast<u8>('T'));
  push32(body, tick);
  body.push_back(config_.seatCount);

  const std::vector<Slot>* row = nullptr;
  auto it = table_.find(tick);
  if (it != table_.end()) row = &it->second;

  for (u8 seat = 0U; seat < config_.seatCount; ++seat) {
    PlayerTick& player = out.players[seat];
    if (isBotSeat(seat)) {
      player.bot = true;
    } else if (row != nullptr && seat < row->size() && (*row)[seat].has) {
      // The input this seat aimed at this tick, in time.
      player.input = (*row)[seat].input;
    } else if (hasInput_[seat] && lastInputTick_[seat] <= tick &&
               tick - lastInputTick_[seat] < config_.botTakeoverTicks) {
      // Around, but this tick's input missed the window: hold the newest.
      player.input = lastInput_[seat];
    } else if (tick >= config_.firstTick && tick - config_.firstTick < config_.botTakeoverTicks) {
      // Opening grace: no input for this tick yet, but the match has only
      // just begun. Crucially, a FUTURE input (aimed at tick+delay) does not
      // count as present here and is never applied early.
      if (hasInput_[seat] && lastInputTick_[seat] <= tick) player.input = lastInput_[seat];
      player.bot = false;
    } else {
      // Silent for too long: the AI plays this kid, and the whole table with it.
      player.input = lastInput_[seat];
      player.bot = true;
    }
    const std::vector<u8> encoded = encodeInput(player.input);
    body.push_back(encoded[0]);
    body.push_back(encoded[1]);
    body.push_back(encoded[2]);
    body.push_back(player.bot ? 1U : 0U);
  }
}

void NetSession::execute(u32 tick, const std::vector<u8>& body) {
  ledger_ = fnv1a(ledger_, body.data(), body.size());
  if (config_.hashEveryTicks != 0U && tick % config_.hashEveryTicks == 0U) {
    ownCheckpoints_.emplace_back(tick, ledger_);
    std::vector<u8> packet;
    packet.push_back(static_cast<u8>('H'));
    push32(packet, tick);
    push64(packet, ledger_);
    outbox_.push_back(std::move(packet));
  }
  for (auto it = peerClaims_.begin(); it != peerClaims_.end();) {
    if (it->first == tick) {
      if (it->second != ledger_) desynced_ = true;
      it = peerClaims_.erase(it);
    } else {
      ++it;
    }
  }
}

void NetSession::settleClaim(u32 tick, u64 hash) {
  if (tick < execTick_) {
    // Already played that far: compare against the ledger I recorded then.
    for (const auto& checkpoint : ownCheckpoints_) {
      if (checkpoint.first == tick) {
        if (checkpoint.second != hash) desynced_ = true;
        return;
      }
    }
    return;  // before my time or hashing off — nothing to compare.
  }
  if (tick - execTick_ > 512U || config_.hashEveryTicks == 0U ||
      tick % config_.hashEveryTicks != 0U) return;
  for (const auto& claim : peerClaims_) {
    if (claim.first == tick) {
      if (claim.second != hash) desynced_ = true;
      return;
    }
  }
  peerClaims_.emplace_back(tick, hash);
}

void NetSession::prune() {
  // What happened more than a few hundred ticks ago is settled history.
  const u32 floor = execTick_ > 512U ? execTick_ - 512U : 0U;
  while (!table_.empty() && table_.begin()->first < execTick_) {
    table_.erase(table_.begin());
  }
  while (!inbox_.empty() && inbox_.begin()->first < execTick_) {
    inbox_.erase(inbox_.begin());
  }
  auto prunePairs = [floor](std::vector<std::pair<u32, u64>>& pairs) {
    pairs.erase(std::remove_if(pairs.begin(), pairs.end(),
                               [floor](const std::pair<u32, u64>& entry) { return entry.first < floor; }),
                pairs.end());
  };
  prunePairs(ownCheckpoints_);
  prunePairs(peerClaims_);
}

std::vector<std::vector<u8>> NetSession::drainPackets() {
  std::vector<std::vector<u8>> out;
  out.swap(outbox_);
  return out;
}

void NetSession::receive(const std::vector<u8>& packet) {
  if (packet.size() < 2U) return;
  const u8* bytes = packet.data();
  const usize size = packet.size();
  const u8 kind = bytes[0];

  if (kind == static_cast<u8>('I')) {
    if (!host_ || size < 8U) return;
    const u32 tick = read32(bytes + 1);
    if (tick < execTick_ || static_cast<u64>(tick - execTick_) > static_cast<u64>(config_.inputDelayTicks) + 64U) return;
    const u8 seat = bytes[5];
    if (seat >= config_.seatCount) return;
    PlayerInput input;
    if (!decodeInput(bytes + 6, size - 6U, input)) return;
    if (!hasInput_[seat] || tick >= lastInputTick_[seat]) {
      lastInput_[seat] = input;
      lastInputTick_[seat] = tick;
      hasInput_[seat] = true;
    }
    std::vector<Slot>& row = table_[tick];
    if (row.size() < config_.seatCount) row.resize(config_.seatCount);
    row[seat] = {input, true};
    return;
  }

  if (kind == static_cast<u8>('T')) {
    if (host_ || size < 6U) return;
    const u32 tick = read32(bytes + 1);
    const u8 count = bytes[5];
    if (count != config_.seatCount || size != 6U + static_cast<usize>(count) * 4U) return;
    if (tick < execTick_ || tick - execTick_ > 512U) return;
    PendingTick pending;
    pending.body = packet;
    pending.frame.tick = tick;
    pending.frame.players.assign(count, PlayerTick{});
    for (u8 seat = 0U; seat < count; ++seat) {
      const u8* entry = bytes + 6U + static_cast<usize>(seat) * 4U;
      decodeInput(entry, 3U, pending.frame.players[seat].input);
      pending.frame.players[seat].bot = entry[3] != 0U;
    }
    inbox_[tick] = std::move(pending);  // a duplicate overwrites, harmlessly
    return;
  }

  if (kind == static_cast<u8>('H')) {
    if (size != 13U) return;
    settleClaim(read32(bytes + 1), read64(bytes + 5));
    return;
  }
}

bool NetSession::step(const PlayerInput& local, TickFrame& out) {
  const PlayerInput quantized = quantizeInput(local);
  const u32 target = execTick_ + config_.inputDelayTicks;

  if (host_) {
    std::vector<Slot>& row = table_[target];
    if (row.size() < config_.seatCount) row.resize(config_.seatCount);
    row[config_.seat] = {quantized, true};
    if (!hasInput_[config_.seat] || target >= lastInputTick_[config_.seat]) {
      lastInput_[config_.seat] = quantized;
      lastInputTick_[config_.seat] = target;
      hasInput_[config_.seat] = true;
    }
    // The start barrier: nobody left behind at kick-off. A guest's first
    // INPUT proves its subscription is live (same connection, in order), so
    // holding the first tick until every human has spoken means tick 0
    // reaches everyone who will ever play. The bound keeps one silent phone
    // from freezing the room; after it, the takeover rule owns that seat.
    if (barrierWaits_ < config_.startBarrierTicks) {
      for (u8 seat = 0U; seat < config_.seatCount; ++seat) {
        if (!isBotSeat(seat) && !hasInput_[seat]) {
          ++barrierWaits_;
          return false;
        }
      }
    }
    std::vector<u8> body;
    assemble(execTick_, out, body);
    outbox_.push_back(body);  // the TICK packet IS the canonical body
    execute(execTick_, body);
    ++execTick_;
    prune();
    return true;
  }

  {
    std::vector<u8> packet;
    packet.push_back(static_cast<u8>('I'));
    push32(packet, target);
    packet.push_back(config_.seat);
    const std::vector<u8> encoded = encodeInput(quantized);
    packet.push_back(encoded[0]);
    packet.push_back(encoded[1]);
    packet.push_back(encoded[2]);
    outbox_.push_back(std::move(packet));
  }
  auto it = inbox_.find(execTick_);
  if (it == inbox_.end()) return false;
  out = it->second.frame;
  execute(execTick_, it->second.body);
  inbox_.erase(it);
  ++execTick_;
  prune();
  return true;
}

}  // namespace kimia::net
