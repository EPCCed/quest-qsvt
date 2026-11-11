# Domain Docs

This repository uses a **single-context** domain layout:

- `GLOSSARY.md` at the repository root defines shared vocabulary.
- `docs/adr/` holds architecture decision records when decisions are recorded.

## Before exploring

Read the root `GLOSSARY.md` and any ADRs relevant to the area being explored.
If either is absent, proceed silently. The domain-modeling skill creates these
lazily when terms or decisions are resolved; setup creates no placeholder ADRs.

Follow the authority order in [AGENTS.md](../../AGENTS.md): production code and
tests establish implemented behavior, the [active manual](../index.md) describes
supported theory and workflows, primary papers support mathematical claims,
and `docs/history/` provides historical provenance.

## Use the glossary vocabulary

Use the glossary's terms in issue titles, proposals, hypotheses, and tests.
Respect its explicitly avoided synonyms. If a needed concept is missing,
reconsider invented terminology or record the gap for domain-modeling.

## Surface ADR conflicts

When a proposal contradicts an existing ADR, identify the ADR and explain why
the decision should be reopened rather than silently overriding it.
