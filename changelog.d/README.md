# Changelog fragments

A PR that changes something a user of the engine can see adds one small file here instead of editing
`CHANGELOG.md`. Two PRs then never touch the same lines, so they cannot conflict. At release time
`scripts/collect-changelog.sh x.y.z` folds the fragments into a new version section and deletes them
(see [docs/releasing.md](../docs/releasing.md)).

## The file

Name it `<short-slug>.<category>.md`, with a category of `added`, `changed`, `deprecated`, `removed`, `fixed` or
`security`. The slug is only there to keep names apart, so use something like the feature (`textured-quads.added.md`).
The content is the entry exactly as it should appear in the changelog: a bullet that starts with `- `, in the style of
the entries in `CHANGELOG.md` (bold name first, then what it does; Provisional features say so). It may run over
several lines; indent the continuation lines by two spaces.

```
- **Corner slip for rising bodies** (`collision::MoveOptions::cornerSlip`, Provisional): `MoveY` can slide a
  rising body past a ceiling corner. Off by default.
```

One PR may add several fragments (one per entry). A PR that only changes docs or tests needs none.

CI runs `scripts/collect-changelog.sh --check` and fails on a badly named or empty fragment, or one that does not
start with `- `.

Entries still written directly under `[Unreleased]` in `CHANGELOG.md` are kept: the release script moves them into
the new section together with the fragments.
