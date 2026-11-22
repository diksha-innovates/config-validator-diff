# config-validator-diff

A C++20 CLI that validates JSON configs against a declarative schema and semantically
diffs two configs — with JSON Pointer error paths, line/column-accurate JSON syntax
errors, ignore rules for volatile fields, and a severity policy for classifying diffs.

## Problem

Config files drift silently: a typo breaks a type, a deploy changes three unrelated
fields at once, and `diff -u` on two JSON files gives you a wall of reformatted braces
instead of "port changed from 8080 to 9090." I wanted a tool that (a) tells you exactly
*where* (as a JSON Pointer, not a line number that shifts every time someone reformats)
a config violates a schema, and (b) tells you exactly *what* changed semantically
between two configs, with a way to say "I don't care if `last_deployed` changes."

## Features

- Schema validation subset: `type` (incl. `integer` vs `number` distinction, and
  any-of via an array), `required`, `properties` (nested objects), `items` /
  `minItems` / `maxItems` (arrays), `minimum` / `maximum`, `enum`, `pattern` (regex).
- Invalid JSON is reported with a 1-based **line and column**, computed from the raw
  source text — not just nlohmann's raw byte offset.
- Validation errors carry a **JSON Pointer path** (`/database/host`, `/tags/0`), not a
  line number, since schema violations are about structure, not formatting.
- Recursive semantic diff: added / removed / modified, with documented array-handling
  semantics (position-by-position, not an LCS alignment — see Design decisions).
- **Ignore rules**: a JSON array of JSON-Pointer-style glob patterns (`/metadata/*`,
  `/items/*/timestamp`) — matched subtrees are skipped entirely during diffing, not
  just hidden from the report.
- **Severity policy**: a JSON file mapping path globs to `info`/`warn`/`critical`,
  first-match-wins, with an explicit default (itself defaulting to `critical` — unknown
  changes are never silently downgraded).
- Text and JSON report formats for both `validate` and `diff`.
- No silent type coercion anywhere: a JSON string `"5"` never satisfies
  `{"type": "number"}`, and `5.0` (a float literal) never satisfies `{"type":
  "integer"}`.
- Deterministic output: object keys are always visited in sorted order (for free,
  since nlohmann's default `json` type stores objects in a `std::map`), regardless of
  the input files' own key order.
- Exit codes (see table below) distinguish "the tool failed to run" from "the tool ran
  and found a problem," so the CLI is scriptable in CI.

## Architecture

```mermaid
flowchart TD
    A[main.cpp: hand-rolled --flag arg parsing] --> B{subcommand}
    B -->|validate| C[LoadJsonFile: schema]
    B -->|validate| D[LoadJsonFile: config]
    C --> E[ValidateAgainstSchema]
    D --> E
    E --> F[RenderValidationText / RenderValidationJson]
    B -->|diff| G[LoadJsonFile: old, new]
    B -->|diff| H[LoadJsonFile: ignore rules]
    B -->|diff| I[LoadJsonFile: severity policy]
    G --> J[DiffJson]
    H --> J
    J --> K[SeverityPolicy.Classify per entry]
    I --> K
    K --> L[RenderDiffText / RenderDiffJson]
```

## Module-by-module walkthrough

- **`json_pointer.{hpp,cpp}`**: the shared currency of the whole tool — paths are
  `std::vector<std::string>` segments, not strings, until the very last render step
  (`PointerToString`, with proper RFC 6901 `~0`/`~1` escaping). Also owns the glob
  matcher (`PointerMatchesGlob`) used by both ignore rules and severity policy rules —
  one wildcard syntax, two consumers.
- **`json_loader.{hpp,cpp}`**: wraps `nlohmann::json::parse`, catching
  `parse_error` and converting its byte offset into a 1-based (line, column) by
  scanning the original source text (`ByteOffsetToLineCol`). Distinguishes
  `LoadErrorKind::IoError` (file missing/unreadable) from `ParseError` (malformed
  JSON) — `main.cpp` maps these to different exit codes for `validate`.
- **`schema.{hpp,cpp}`**: `ValidateNode` is one recursive function that checks, in
  order: `type` (returns early on mismatch — further checks on a wrong-typed value
  aren't meaningful), `required`/`properties` for objects, `items`/`minItems`/
  `maxItems` for arrays, `minimum`/`maximum` for numbers, `enum`, `pattern`. Every
  check appends to a flat `std::vector<ValidationError>` carrying a `PointerSegments`
  path, rather than throwing — a schema can have many violations, and we want all of
  them in one run, not fail-fast on the first.
- **`diff.{hpp,cpp}`**: `DiffNode` recurses on structural equality
  (`old_value == new_value`, nlohmann's deep equality) as a fast exit, then branches on
  object vs. array vs. scalar. Objects visit the **union** of both sides' keys in
  sorted order. Arrays are compared **by index**, documented as a real limitation, not
  hidden (see Design decisions). Ignore-glob matching happens once per node, before
  any work for that subtree, so an ignored path's children are never even visited.
- **`policy.{hpp,cpp}`**: `SeverityPolicy::Classify` is a linear first-match-wins scan
  over rules parsed from a JSON file; unmatched paths fall back to an explicit default
  severity (itself defaulting to `critical`).
- **`report.{hpp,cpp}`**: pure rendering — takes the already-computed
  `ValidationError`/`DiffEntry` vectors and a `SeverityPolicy`, produces either a
  human-readable multi-line string or an `nlohmann::json` value. No validation/diff
  logic lives here; it only formats what it's given.
- **`main.cpp`**: hand-rolled `--flag value` parsing (no getopt/third-party CLI parser
  — the grammar is simple enough that one wasn't worth a dependency), two subcommands
  (`validate`, `diff`), and the exit-code mapping described below.

## Data flow

**`validate`**: load schema file → load config file → if config JSON itself fails to
parse, report that as a validation error (with line/col) and exit 1, *not* exit 3 (see
Design decisions for why) → otherwise run `ValidateAgainstSchema` → render → exit
0/1.

**`diff`**: load both config files (any load failure here, including malformed JSON,
is exit 3 — see Design decisions) → optionally load ignore-rules file (array of glob
strings) and severity-policy file → `DiffJson` → classify each entry's severity →
render → exit 0/2.

## Design decisions and trade-offs

- **Arrays diffed by index position, not LCS/edit-distance alignment.** A real
  "semantic" array diff (detecting that an element was *inserted* rather than every
  subsequent element *changing*) needs an LCS-style alignment algorithm — solvable,
  but a meaningfully different piece of work from the rest of this tool, and it has
  its own ambiguity (what counts as "the same element" if there's no id field?). I
  scoped it out and documented the position-based semantics explicitly
  (`Diff.ArrayComparedByIndexPosition` test makes the exact behavior a contract, not
  an accident).
- **A config's own malformed JSON is `validate`'s exit 1 ("invalid"), but malformed
  JSON in `diff`'s `--old`/`--new` is exit 3 ("usage/IO error").** These look
  inconsistent at first glance but reflect a real distinction: for `validate`, the
  config *is* the thing under test, so "it's not even valid JSON" is a validation
  finding like any other (and is reported through the same JSON Pointer / line-based
  message path). For `diff`, neither file is "the thing under test" in that sense —
  there's no `diff`-specific concept of "invalid," so a load failure for either input
  can only be a tool-usage/IO problem. This is spelled out explicitly in `--help`-style
  usage text and in the exit-code table below, specifically so it doesn't read as an
  oversight.
- **Default severity is `critical`, not `info`.** A policy file with no matching rule
  for a changed path should not silently hide it — if I'd defaulted to `info`, adding a
  new unexpected field to a config would quietly log as low-severity instead of
  demanding the policy be updated to classify it. "Unclassified is critical" forces
  policy authors to be deliberate.
- **No `additionalProperties`/`patternProperties`/`$ref`/schema composition
  (`allOf`/`anyOf`/`oneOf`).** The spec for this project named a specific subset
  (required/type/min-max/enum/pattern/nested objects/arrays); implementing the rest of
  JSON Schema is its own multi-week project with a lot of edge-case subtlety (e.g. how
  `$ref` interacts with recursive schemas). Documented as unsupported rather than
  partially, silently implemented.
- **`nlohmann::json` (the `std::map`-backed default), not `ordered_json`.** This was a
  deliberate choice, not an oversight: the default type keeps object keys in sorted
  order internally, which gives deterministic iteration (and therefore deterministic
  diff/validation output) for free, without a separate sort step anywhere in `diff.cpp`
  or `schema.cpp`. The cost is that re-serializing a config with `.dump()` won't
  preserve the original file's key order — acceptable here since this tool reports
  *about* configs, it doesn't rewrite them.
- **Ignore rules and severity policy share one glob syntax** (`json_pointer.hpp`'s
  `PointerMatchesGlob`, single `*` wildcard per segment, no `**`). Two different glob
  dialects for two conceptually similar "match this path" features would be a pure
  maintenance cost with no corresponding benefit.
- **Hand-rolled CLI argument parsing instead of a library.** The grammar is `subcommand
  --flag value --flag value ...` with no short flags, no `--flag=value` form, and no
  positional arguments — small enough that a 15-line loop (`ParseFlags` in `main.cpp`)
  is clearer than onboarding a CLI-parsing dependency for it.

## Complexity analysis

- `ValidateAgainstSchema`: O(schema nodes × corresponding value nodes visited) — each
  schema/value pair is visited at most once; no backtracking.
- `DiffJson`: O(size of old + size of new), since both are one recursive pass visiting
  the union of keys at each level.
- `PointerMatchesGlob`: O(path length); checked once per node during diffing, so
  ignore-rule checking is O(diff size × number of ignore rules) overall.
- `SeverityPolicy::Classify`: O(number of rules), linear scan, first match wins —
  fine for the realistic size of a policy file (tens of rules, not thousands).

## Build / run / test

### macOS
```sh
brew install cmake ninja   # if not already present
./scripts/build_and_test.sh
```

### Linux
```sh
sudo apt-get install -y cmake ninja-build
./scripts/build_and_test.sh
```

`scripts/build_and_test.sh` configures/builds/tests the Debug, ASan, and UBSan CMake
variants in turn. nlohmann/json (v3.11.3) and GoogleTest (v1.15.2) are pulled via
CMake `FetchContent` with pinned, hash-verified release tarballs — no system install
required. If `cmake` itself isn't on `PATH`, the script bootstraps one via
`pip install cmake ninja` into a project-local `.venv` (see mini-shell-c's README for
why this machine needed that fallback — a broken Homebrew prefix unrelated to this
project).

Manual equivalent:
```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

## Demo walkthrough (real output, captured on this machine)

```
$ ./build/config-validator-diff validate --schema testdata/schema.json --config testdata/good_config.json
Config is valid.
$ echo $?
0

$ ./build/config-validator-diff validate --schema testdata/schema.json --config testdata/bad_config.json
8 validation error(s):
  /database/host: missing required property
  /mode: value is not one of the allowed 'enum' values
  /name: value does not match pattern '^[a-z][a-z0-9-]*$'
  /port: value 99999 is above maximum 65535
  /replicas: value 0 is below minimum 1
  /tags/0: expected type string, got integer
  /tags/1: expected type string, got integer
  /tags/2: expected type string, got integer
$ echo $?
1

$ ./build/config-validator-diff diff --old testdata/config_v1.json --new testdata/config_v2.json \
    --ignore testdata/ignore_volatile.json --policy testdata/severity_policy.json
4 difference(s):
  [critical] modified /database/host: "db-staging.internal" -> "db-prod.internal"
  [warn] modified /mode: "staging" -> "prod"
  [info] modified /replicas: 2 -> 5
  [critical] added /tags/1: + "critical"
$ echo $?
2
```

Note `/last_deployed` (which differs between `config_v1.json` and `config_v2.json`) is
absent from the diff output entirely — it's listed in `testdata/ignore_volatile.json`.

## Exit codes

| Command    | 0              | 1                                              | 2                | 3                                  |
|------------|----------------|------------------------------------------------|------------------|-------------------------------------|
| `validate` | config is valid| schema violations, **or** config is malformed JSON | n/a           | bad CLI args, missing/unreadable schema file, or missing config file |
| `diff`     | no differences | n/a                                            | differences found (after ignore rules) | bad CLI args, or missing/unreadable/malformed `--old`/`--new`/`--ignore`/`--policy` |

## Testing strategy

43 GoogleTest cases (`tests/`), no filesystem access except the one dedicated
`JsonLoader.MissingFileIsIoError` test — everything else parses in-memory JSON
strings, so the suite runs in well under a second:
- `test_json_pointer.cpp`: escaping, glob matching (exact and wildcard), length
  mismatches.
- `test_json_loader.cpp`: valid parse, line/column accuracy on first-line and
  multi-line errors, missing file, no-coercion sanity check.
- `test_schema.cpp`: every schema keyword (type incl. integer-vs-float, required,
  properties nesting, items/minItems/maxItems, minimum/maximum, enum, pattern),
  error-path correctness for nested objects and array elements, type-array any-of.
- `test_diff.cpp`: added/removed/modified at every nesting level, the documented
  array-by-index behavior, type-change-short-circuits-recursion, ignore globs
  (including wildcard-on-array-index), deterministic key ordering regardless of
  input insertion order.
- `test_policy.cpp`: default severity, first-match-wins, custom default, invalid
  severity string and malformed rule both throwing `std::invalid_argument`.

All 43 tests run three times by `build_and_test.sh`: plain Debug, ASan, UBSan.

## Limitations

- No `additionalProperties`, `patternProperties`, `$ref`, or schema composition
  (`allOf`/`anyOf`/`oneOf`) — see Design decisions.
- Array diffing is position-based, not a semantic/LCS alignment — see Design
  decisions and the `Diff.ArrayComparedByIndexPosition` test for the exact contract.
- Ignore-rule and severity-policy globs support a single `*` wildcard per path
  segment; there is no `**` (match any number of segments).
- `pattern` uses `std::regex`'s ECMAScript grammar via `std::regex_search`
  (substring match, matching JSON Schema's own pattern semantics), not full-string
  `std::regex_match` — a schema author who wants full-string anchoring needs explicit
  `^`/`$`, same as real JSON Schema validators.
- Verified on macOS (Apple Silicon); Linux is covered by CI (`ubuntu-latest`) but not
  separately verified on a physical Linux machine as part of this build.

## Future work

- `additionalProperties: false` support, since "reject unknown keys" is a very common
  real-world schema need I deliberately left out of this subset.
- An opt-in LCS-based array diff mode for callers who want "insert" to show up as one
  `Added` entry instead of shifting every subsequent index.
- `$ref` for schema reuse across files, once the subset above is solid.

## What I learned

The sorted-key-by-default behavior of `nlohmann::json` (vs. `ordered_json`) turned out
to be a genuinely free win for determinism — I'd expected to need an explicit sort
step in both `diff.cpp` and `schema.cpp`'s error collection, and didn't, because the
underlying `std::map` storage does it for me. The more interesting design question was
the exit-code asymmetry between `validate` (malformed config JSON → 1) and `diff`
(malformed `--old`/`--new` → 3) — my first instinct was to make these consistent for
"API cleanliness," but that would have papered over a real semantic difference (is the
file under test, or is it tool input?) rather than reflecting it, so I kept them
different and documented why instead of forcing false consistency.
