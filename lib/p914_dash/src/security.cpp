#include "security.h"

namespace dash {

SecurityStatus securityStatus(const DashStore& store, int64_t now_us) {
  using p914::ImmobilizerMode;
  using p914::NodeState;
  constexpr uint8_t kNode = p914::kNodeSecurity;

  SecurityStatus s;
  if (!store.nodeFitted(kNode)) return s;  // hidden

  auto attention = [&s](SecurityIssue why) {
    s.icon = SecurityIcon::kAttention;
    s.issue = why;
    return s;
  };

  if (store.nodeLost(kNode, now_us)) return attention(SecurityIssue::kNodeLost);
  if (!store.heartbeatSeen(kNode) ||
      store.heartbeat(kNode).node_state == NodeState::kBooting) {
    s.icon = SecurityIcon::kWaiting;
    return s;
  }
  if (store.protocolMismatch(kNode)) return attention(SecurityIssue::kProtocolMismatch);
  if (store.heartbeat(kNode).node_state == NodeState::kFault) {
    return attention(SecurityIssue::kNodeFault);
  }
  if (!store.securityFresh(now_us)) return attention(SecurityIssue::kNoStatus);

  const uint8_t state = store.securityFrame().immobilizer_state;
  switch (p914::immobilizerMode(state)) {
    case ImmobilizerMode::kImmobilized:
      s.icon = SecurityIcon::kImmobilized;
      return s;
    case ImmobilizerMode::kBlockPending:
      s.icon = SecurityIcon::kBlockPending;
      return s;
    case ImmobilizerMode::kDisarmed:
      s.icon = SecurityIcon::kDisarmed;
      return s;
    case ImmobilizerMode::kArmed:
      if (store.heartbeat(kNode).node_state != NodeState::kRunning) {
        return attention(SecurityIssue::kNodeFault);
      }
      if (!p914::immobilizerLinkUp(state)) return attention(SecurityIssue::kNoLink);
      s.icon = SecurityIcon::kArmed;
      return s;
    default:
      return attention(SecurityIssue::kImmobilizerFault);
  }
}

const char* securityLabel(const SecurityStatus& s) {
  switch (s.icon) {
    case SecurityIcon::kHidden: return "NOT FITTED";
    case SecurityIcon::kWaiting: return "STARTING";
    case SecurityIcon::kArmed: return "ARMED";
    case SecurityIcon::kDisarmed: return "DISARMED";
    case SecurityIcon::kImmobilized: return "RESTART BLOCKED";
    case SecurityIcon::kBlockPending: return "BLOCK PENDING";
    case SecurityIcon::kAttention: break;
  }
  switch (s.issue) {
    case SecurityIssue::kNodeLost: return "NODE LOST";
    case SecurityIssue::kNodeFault: return "NODE FAULT";
    case SecurityIssue::kProtocolMismatch: return "PROTOCOL MISMATCH";
    case SecurityIssue::kNoStatus: return "NO STATUS";
    case SecurityIssue::kImmobilizerFault: return "IMMOBILIZER FAULT";
    case SecurityIssue::kNoLink: return "NO LINK";
    case SecurityIssue::kNone: break;
  }
  return "CHECK";
}

uint8_t cellBars(const DashStore& store, int64_t now_us) {
  constexpr uint8_t kNode = p914::kNodeSecurity;
  if (!store.nodeFitted(kNode) || !store.heartbeatSeen(kNode) || store.nodeLost(kNode, now_us) ||
      store.protocolMismatch(kNode) || !store.securityFresh(now_us)) {
    return kCellUnknown;
  }
  const uint8_t state = store.securityFrame().immobilizer_state;
  if (state == p914::kNaU8) return kCellUnknown;
  if (!p914::immobilizerLinkUp(state)) return 0;
  // AT+CSQ steps: 2 dB each, from -113 dBm (0) to -51 dBm (31).
  const uint8_t csq = store.heartbeat(kNode).node_specific;
  if (csq > 31) return kCellUnknown;
  return csq >= 20 ? 4 : csq >= 15 ? 3 : csq >= 10 ? 2 : 1;
}

}  // namespace dash
