// Dead Space 2 United by Richard Hafer.
#pragma once
namespace grab_transition {
constexpr bool PreferJoint(bool torso, float distance, bool bestTorso, float bestDistance) {
    return distance < 2.5f && (torso != bestTorso ? torso : distance < bestDistance);
}
constexpr bool BlockFire(bool down, bool pending, bool consumed) {
    return down && (pending || consumed);
}
enum class Action { Cancel, Kill, Wait, Retry, Finish };
constexpr Action Next(bool sameHold, bool otherHold, bool dead, bool settled, bool retried, bool freshFire=false) {
    if (otherHold) return Action::Cancel;
    if (!dead) return sameHold ? Action::Kill : Action::Cancel;
    if (!settled && !(freshFire && sameHold)) return Action::Wait;
    if (sameHold) return Action::Finish;
    return retried ? Action::Cancel : Action::Retry;
}
}
