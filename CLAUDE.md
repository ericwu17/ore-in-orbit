# CLAUDE.md

## Docs

How the game plays is specified in `docs/design.md`; controls, saves,
assets, building and the code layout each have a file in `docs/`. When a
change alters what one of them describes, update it in the same change.
Keep `README.md` short: it's the project's showcase, not its reference.

## Git branches

Name branches `claude/<short-kebab-case-description>`, for example `claude/fix-pod-shortage-warning`.

Claude Code on the web makes a branch with a generic name, such as `claude/project-thread-e8um37`, before the session starts. If you are on a branch like that, create a properly named branch from it before your first commit and do your work there. If you are in a local environment, then do not create a new branch unless explicitly instructed to.
