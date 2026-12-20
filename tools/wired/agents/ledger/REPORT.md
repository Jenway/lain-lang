# Ledger asset clearing topology packages

## Published packages

The ledger package set is published in build/wired_pkgs:

| Package | required_effects | Responsibility |
| --- | --- | --- |
| ledger/open | 0 | buf-alloc 4 initializes four accounts (accounts 0/1/2 and fee account 3) |
| ledger/risk_plugin | 0 | Pure risk policy plugin taking i64 scalars bal amount fee and returning 0/1 |
| ledger/transfer | 2 (bit 1 voucher consumption) | Linear linear:1 voucher posting; on success debits amount+fee and credits amount, and allocates a linear:buf fee receipt |
| ledger/fee_sink | 0 | Reads and buf-frees the fee receipt, posting the fee to account 3 |
| ledger/clear | 2 | End-to-end clearing: open accounts, read balances, call-restricted 0 @ledger/risk_plugin approval, transfer, fee posting, print four balances/total/conservation flag, free account buffer |
| ledger/clear_demo | 2 | Positive root region: from=0 to=1 amount=200 fee=5 |
| ledger/clear_demo_reject | 2 | Rejection root region: amount=99999, risk policy rejects and balances stay unchanged |

## Linear and conservation design

- Each transfer voucher has type linear:1 and is consumed exactly once in both
  branches through (perform 1 voucher), with the result returned. It cannot be
  duplicated or dropped by the linear count.
- The fee receipt is linear:buf, allocated in both success and failure branches of
  ledger/transfer, and can only be read, freed, and posted by ledger/fee_sink.
- Omitting ledger/fee_sink leaves a dangling linear port and tx_commit returns
  ERR_DANGLING_PORT. Reusing a voucher returns ERR_PORT_OCCUPIED; connecting a
  linear port to a dup node returns ERR_LINEAR_VIOLATION.
- Initial account total is 1000+500+250+0=1750. Successful clearing produces
  795+700+250+5=1750; risk rejection produces 1000+500+250+0=1750.
- The risk plugin receives i64 scalars only and cannot touch linear account
  buffers; all policy calls use call-restricted 0. A violating plugin that performs
  effect bit 5 reports required_effects=32, and the restricted call rejects it with
  ERR_EFFECT_FIREWALL (required_effects=32, allowed_effects=0).

## Recorded verification results

- S1 eval/publish results: ledger/open, ledger/risk_plugin, ledger/fee_sink
  required_effects 0; ledger/transfer, ledger/clear, ledger/clear_demo,
  ledger/clear_demo_reject required_effects 2.
- Successful demo reduce: outputs [795,700,250,5,1750,1], fuel_used 1016,
  stdout decimal lines 795, 700, 250, 5, 1750, 1.
- Rejection demo reduce: outputs [1000,500,250,0,1750,1], fuel_used 806.
- Fresh-session pkg_load of all seven packages reproduced the same demo and
  rejection outputs.
- Emitted C99 for both root regions compiled and ran natively with matching
  stdout.
- Risk gate checks: risk_ok_gate outputs [1] fuel_used 81; risk_rej_gate outputs
  [0] fuel_used 81.
- Linear/effect negative checks: missing fee rejected with ERR_DANGLING_PORT and
  rollback; duplicate entry rejected with ERR_PORT_OCCUPIED and rollback; rogue
  plugin required_effects=32; rogue and forged callers rejected with
  ERR_EFFECT_FIREWALL and rollback; low-level dup linear wire rejected with
  ERR_LINEAR_VIOLATION and rollback left the region unwired.
- Recorded assertion run: failures=0 checks=59.

The published .pkg files in build/wired_pkgs are retained deliverables.
