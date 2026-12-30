# CLAUDE.md

@AGENTS.md

## Claude Code specifics

- **Subagents** (`.claude/agents/`):
  - `uwp-implementer`: implements a roadmap item end to end (code, preview, build).
  - `ui-reviewer`: renders the previews and reviews them against the concept art and the blade reference.
  - `reference-miner`: extracts algorithms from the read-only donor repos, with `file:line` citations.
  - `xbox-tester`: builds, deploys to a console and records measured results.
- **Skills** (`.agents/skills/`): `ui-preview` (render and inspect screenshots),
  `xbox-deploy` (build, bump, deploy, tile-launch checklist).
- Sibling repos on the maintainer's machines: `../xb-homebrew-vault`,
  `../x-files-uwp`, `../xbox-uwp-lab`, `../_references/*` (read-only).
- After a UI change, always `Read` the PNGs in `out/preview/` before reporting.
