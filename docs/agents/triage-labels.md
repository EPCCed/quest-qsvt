# Triage Labels

Map the engineering skills' canonical triage roles to these Beads labels:

| Canonical role | Beads label | Meaning |
| --- | --- | --- |
| `needs-triage` | `needs-triage` | Maintainer needs to evaluate the issue |
| `needs-info` | `needs-info` | Waiting for more information |
| `ready-for-agent` | `ready-for-agent` | Fully specified, ready for an agent |
| `ready-for-human` | `ready-for-human` | Requires human implementation |
| `wontfix` | `wontfix` | Will not be actioned |

Apply a label with `bd label add <id> <label>` and remove it with
`bd label remove <id> <label>`. Inspect labels with `bd label list <id>`.
Beads attaches labels to issues; this setup does not need a separate label
creation step.

Labels describe triage outcomes. Use Beads status and dependencies to track
progress and blockers; check `bd ready` before claiming implementation work.
