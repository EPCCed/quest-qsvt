# Issue Tracker

This repository tracks all tasks in **Beads**, using the `bd` CLI. Engineering
skills must translate issue operations into this workflow. Git remotes do not
select the issue tracker.

## Workflow

1. Run `bd prime` for current workspace guidance; if it prints nothing, run
   `bd where`. Use the repository's `.agents/skills/beads/SKILL.md` for guidance.
2. Find existing work with `bd ready`, `bd list --status=open`, or
   `bd list --status=in_progress`; inspect the issue with `bd show <id>`.
3. Claim the issue with `bd update <id> --claim` before implementation.
4. Create new work with
   `bd create "Short title" --description="Scope and completion criteria" --type=task --priority=2`.
   Record dependencies with `bd dep add <issue> <depends-on>`.
5. Update scope or handoff notes with `bd update <id> --description="..."` or
   `bd update <id> --append-notes="..."`. Use flags rather than interactive `bd edit`.
6. After completing and validating the work, run
   `bd close <id> --reason="Completed and validated"`.

Prefer `--json` when parsing output. Use [the triage label mapping](triage-labels.md)
for label operations. Store persistent project knowledge with `bd remember`.

Beads is the durable task source of truth; `.beads/issues.jsonl` is a passive
export. Do not create parallel task records in GitHub Issues or Markdown TODO
files. Follow the conservative profile in [AGENTS.md](../../AGENTS.md): commit,
push, and Dolt remote sync require explicit authorization.
