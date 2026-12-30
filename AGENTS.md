# foot

Read `CLAUDE.md` first: it covers the tab, split and agent-status features this fork adds.

## Code Review Rules

### Fork behavior

- Treat a crash, a use-after-free or a hang in the tab, split pane or window-state code as P1.
- Review the fork's own changes. Do not report style differences from upstream foot.

### Dependency updates

- For a major update, or a minor one below 1.0, read the release notes of every version in between and check each place CI, `scripts/` or `tests/` uses the tool.
- For an update to a GitHub Action, compare the inputs and outputs the files in `.github/` use with the new version, and check whether it needs another runner, Node version or token permission. Actions stay pinned to a full commit hash with the version in a comment.
- `.github/requirements-ci.txt` is compiled from `.github/requirements-ci.in`, with hashes. The two must agree.
- The coverage minimum may go up, never down.
