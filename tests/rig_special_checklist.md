# 0.1.3.320 - Single-player bench: RIG and RivetGun Special slots

- Load a campaign save. Open Bench, page through every weapon and the RIG once, then close.
- The log must show `bench special: tree ... dump` for the RIG and RivetGun trees and one
  `linked` line each: `RIG special: Super Kinesis linked` and `rivet special: Rivet Stasis linked`.
  Any other `bench special:` line names the reason a slot is missing - send that log.
- Bench - RIG: SP beside the lower-right Kinesis Damage node, locked until that node is bought.
  Buy it: corner notice "RIG SPECIAL", `RIG special: Super Kinesis active`, and a living Pack
  member dies to the aimed grab. Reload the save: SP stays, `Super Kinesis active` again.
- Bench - Rivet Gun: SP next to the deepest rivet upgrade, locked until it is bought.
  Buy it: corner notice "RIVET STASIS", `rivet special: Rivet Stasis active`, then rivet hits
  slow enemies (half speed, RivetStasisMs per hit). Before the purchase rivet hits are normal.
- With SP unfilled in single player, rivet hits must NOT slow (the 0.1.3.317 INI-only behaviour
  stays for co-op and other modes).
- Save to a separate slot, reload, check both slots and both effects. Reset a tree and check the
  refund includes SP and its effect ends.
