# 0.1.3.320 - Single-player bench: RIG and RivetGun Special slots

- Load a campaign save. Open Bench, page through every weapon and the RIG once, then close.
- The log must show `bench special: tree ... dump` for the RIG and RivetGun trees and one
  `linked` line each: `RIG special: Super Kinesis linked` and `rivet special: linked`.
  Any other `bench special:` line names the reason a slot is missing - send that log.
- Bench - RIG: SP beside the lower-right Kinesis Damage node, locked until that node is bought.
  Buy it: corner notice "RIG SPECIAL", `RIG special: Super Kinesis active`, and a living Pack
  member dies to the aimed grab. Reload the save: SP stays, `Super Kinesis active` again.
- Bench - Rivet Gun: SP next to the deepest rivet upgrade, locked until it is bought.
  Buy it: corner notice "RIVET SPECIAL", `bench special: RIVET SPECIAL active`, then holding the
  trigger keeps firing (full auto). Before the purchase the Rivet Gun is semi-auto. (0.1.3.332:
  the hit stasis was removed; rivet hits never slow enemies.)
- With SP unfilled in single player the Rivet Gun must stay semi-auto ([Loadout] RivetFullAuto
  alone drives it in co-op and other modes).
- Save to a separate slot, reload, check both slots and both effects. Reset a tree and check the
  refund includes SP and its effect ends.
