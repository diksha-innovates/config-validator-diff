# Interview Questions — config-validator-diff

All answers are written in my own voice, grounded in the actual code in this repo.
File/function references are real.

## a) Pitches & architecture walkthrough

**1. Give me the 60-second pitch.**
It's a C++20 CLI with two subcommands: `validate` checks a JSON config against a
declarative schema (a documented subset — type, required, min/max, enum, pattern,
nested objects, arrays) and reports violations as JSON Pointer paths; `diff`
recursively compares two configs and reports added/removed/modified fields, with
glob-based ignore rules for volatile fields and a severity policy that classifies each
change as info/warn/critical. Everything is deterministic — same inputs always produce
byte-identical output — and nothing is silently coerced: a JSON string `"5"` never
satisfies a `number` type.

**2. Give me the 3-minute version.**
`json_loader.cpp` wraps `nlohmann::json::parse` and turns its raw byte-offset parse
errors into 1-based line/column by scanning the source text directly — that's
`ByteOffsetToLineCol`. `json_pointer.cpp` is the shared vocabulary: paths are
`std::vector<std::string>` segments, not strings, until the final render step, and it
owns one glob-matching function (`PointerMatchesGlob`, single-segment `*` wildcard)
used by both ignore rules and severity policy — same syntax, two consumers.
`schema.cpp`'s `ValidateNode` recurses through a schema/value pair checking type (with
an early return on mismatch, since further checks on a wrong-typed value are
meaningless), required/properties for objects, items/minItems/maxItems for arrays,
min/max for numbers, enum, and pattern — collecting every violation into a flat vector
rather than failing fast, so one run reports everything wrong, not just the first
thing. `diff.cpp`'s `DiffNode` does a fast equality check first, then recurses on
objects (visiting the sorted union of both sides' keys) or arrays (by index position —
a documented limitation, not a semantic LCS diff) or scalars. `policy.cpp` classifies
each diff path against a list of glob rules, first match wins, defaulting to
`critical` if nothing matches. `report.cpp` is pure rendering — no logic, just takes
already-computed results and a policy and produces text or JSON. `main.cpp` ties it
together with hand-rolled `--flag value` parsing and the exit-code scheme.

**3. Walk me through the architecture, but assume I'm about to read the code.**
Start with `include/cvd/json_pointer.hpp` since every other module depends on
`PointerSegments`. Then `json_loader.hpp`/`.cpp` for how parse errors become line/col.
Then `schema.hpp`/`.cpp` and `diff.hpp`/`.cpp` — read them side by side, since they
share the recursive-descent-over-a-JSON-tree shape even though one compares a value to
a schema and the other compares two values. Then `policy.hpp`/`.cpp` and
`report.hpp`/`.cpp`. Finish with `main.cpp`, which is pure orchestration — if you
understand the five modules above, `main.cpp` has no surprises left in it.

## b) Module-by-module

**4. Why are JSON Pointer paths represented as `std::vector<std::string>`
(`PointerSegments`) instead of just building the escaped string directly as you go?**
Because escaping (`~` → `~0`, `/` → `~1`) is only needed once, at the very end, when
the path is actually rendered for a human or a JSON report (`PointerToString` in
`json_pointer.cpp`). If I built the escaped string incrementally, every intermediate
consumer — the glob matcher, equality checks, `AppendSegment` — would have to either
work on escaped text (fragile: is `~1` one character or two when you're matching a
wildcard?) or constantly re-parse it back into segments. Keeping segments as the
canonical representation and escaping only at render time means `PointerMatchesGlob`
can do simple segment-by-segment string comparison with zero escaping logic.

**5. Why does `ValidateNode` return early after a type mismatch instead of continuing
to check `required`/`items`/`enum`/etc. on the same node?**
Because those checks assume a correctly-typed value — `required`/`properties`
presuppose an object, `items`/`minItems` presuppose an array. If `value` is actually a
string where an object was expected, checking "does it have required key X" doesn't
even type-check conceptually (a string doesn't "have keys"); the code *could* defend
against that with `value.is_object()` guards everywhere, but that's duplicating the
type check the function already did. One early return after the type check keeps every
later block able to assume the right JSON kind.

**6. Why collect every validation error into a vector instead of throwing/returning on
the first one?**
Because a config can be wrong in five independent ways at once, and a user fixing
config files one error at a time (rerun, see next error, fix, rerun...) is a much
worse workflow than seeing all five at once. The cost is that `ValidateNode` has to be
careful about which checks are safe to continue after (see Q5 — type mismatches do
stop further checks on that node, since they're not independent problems, they're the
same problem cascading).

**7. What does `json_loader.cpp`'s `ByteOffsetToLineCol` do with a byte offset that's
past the end of the text (e.g. "unexpected end of input")?**
It clamps: `target = std::min(target, text.size())`. nlohmann's parse errors for
truncated input report a byte position at or past the end of what was actually parsed,
and without clamping, the scan loop (`for i < target`) would read past the buffer —
undefined behavior for a `std::string` index, since `operator[]` doesn't bounds-check.
Clamping to `text.size()` means "the error is at the end of the file," which is exactly
true for an unexpected-EOF error.

**8. Why does `diff.cpp` check `IsIgnored` both at the top of `DiffNode` *and* again for
each child key/index inside the object/array branches?**
Two different things need checking at two different points. The top-level check
(before computing `old_value == new_value`) catches the case where the *current* node
itself matches an ignore glob — e.g. the whole `/metadata` subtree. The per-child check
inside the object/array loop catches ignore globs that target something *under* the
current node specifically, like `/items/*/timestamp` — by the time you're iterating
`items`' children, you're not re-entering `DiffNode` for `/items` itself (that check
already passed), so each child path has to be checked against ignore globs
individually before deciding whether it's Added/Removed or needs recursion.

**9. Why does `policy.cpp`'s `SeverityPolicy::Classify` use first-match-wins instead of
most-specific-match-wins?**
Simplicity and predictability: first-match-wins means the policy author controls
precedence explicitly by rule *order* in the file, which is easy to reason about and
debug (read top to bottom, that's the precedence). Most-specific-match-wins requires
defining "specificity" for glob patterns with wildcards — is `/a/*/c` more specific
than `/a/b/*`? — which adds a whole subsystem of tie-breaking rules for a feature
(severity classification) that doesn't need that complexity in this tool's scope.

**10. Why does `report.cpp` take a `SeverityPolicy` as a parameter instead of having
`DiffEntry` carry its own severity field computed at diff time?**
Separation of concerns: `DiffJson` (in `diff.cpp`) answers "what changed," which is a
property of the two JSON documents alone — it has no business depending on a
policy file. Severity is a property of *how you want to react* to a change, which is
orthogonal and swappable (the same diff, classified against two different policy
files, could be "all critical" in one and "mostly info" in the other). Keeping them
separate means `DiffJson` is testable and reusable without ever touching a policy
file (see `test_diff.cpp`, which never constructs a `SeverityPolicy`).

**11. What does `main.cpp`'s `ParseFlags` do with `--flag` as the very last argument
(no value following it)?**
Returns `false` (malformed arguments) via the `if (i + 1 >= argc) return false;` check
— the caller (`main`) then prints usage and exits 3. I added this specifically because
my first version of this loop had a double-increment bug (incrementing `i` both in the
`for`-loop header and in the body) that `-Wfor-loop-analysis` caught at compile time
as an error (since `-Werror` is on) — rewriting it as a `while` loop with a single,
explicit `i += 2` per flag/value pair fixed it and made the "what if there's no value"
case easier to reason about too.

## c) Design trade-offs / "why not X"

**12. Why not use a real CLI-parsing library (CLI11, cxxopts) instead of hand-rolling
`ParseFlags`?**
The grammar is deliberately minimal: `subcommand --flag value --flag value ...`, no
short flags, no `--flag=value` syntax, no positional args beyond the subcommand name.
A 15-line loop covers that completely and has zero build-time cost (no FetchContent
fetch, no extra include). I already had to justify two FetchContent dependencies
(nlohmann/json, which is core to the whole project, and GoogleTest, for tests) — adding
a third for argument parsing this simple would be dependency creep.

**13. Why not use `ordered_json` to preserve each file's original key order in
output?**
Determinism was a hard requirement (global rule, not just my preference) — the same
logical diff/validation result must produce byte-identical output regardless of how
the input files happened to order their keys. `ordered_json` preserves insertion
order, which means the *same diff* between two configs could print in different
orders depending on which file's keys happened to come first — exactly what I didn't
want. The default `nlohmann::json` (std::map-backed, alphabetically ordered) gives
that determinism without an explicit sort step anywhere in my code.

**14. Why not implement a full JSON Schema (draft 2020-12) validator instead of a
subset?**
Full JSON Schema includes `$ref` (schema reuse, including recursive self-reference),
schema composition (`allOf`/`anyOf`/`oneOf`/`not`), conditional schemas
(`if`/`then`/`else`), and format validators — each with real edge-case subtlety (how do
you report a good error message when a value fails all three branches of `anyOf`?).
The assignment scoped this project to a specific, useful subset; implementing the rest
is multiple additional weeks of work with proportionally more edge cases than value for
this project's purpose. Documented as unsupported, not silently partial.

**15. Why diff arrays by index instead of computing a real list diff (LCS/edit
distance)?**
An LCS-based "this element was inserted, everything after it is unchanged" diff needs
a notion of "same element" to align on, and for arbitrary JSON array elements (not
objects with an obvious id field) that's ambiguous — do two structurally-equal numbers
at different positions count as "the same element that moved," or two independent
coincidences? Index-based comparison has no such ambiguity: it's always well-defined,
if occasionally noisy (one insert shows as N "modified" entries instead of one
"added"). I chose the unambiguous, well-defined option and documented the trade-off
rather than the more "impressive"-sounding but ambiguous one.

**16. Why does a malformed config in `validate` map to exit 1, but a malformed file in
`diff` maps to exit 3?**
Covered in depth in the README's Design decisions, but the short version: for
`validate`, the config file *is* the artifact under test, so "not even valid JSON" is
itself a validation finding (reported through the same error-message path, with
line/col). For `diff`, neither `--old` nor `--new` plays that "artifact under test"
role in the same sense — `diff` has no concept of "invalid," only "differs" or
"doesn't," so a load failure for either side can only be a tool-level problem, which is
what exit 3 means everywhere else too.

**17. Why is the default severity `critical` instead of `info` or `warn`?**
An unclassified change being low-severity by default means a policy file that simply
forgets to classify a newly-added config field silently treats it as unimportant. A
default of `critical` forces the policy author to be deliberate — if you want to
suppress something, you write a rule for it; silence is never read as "safe to
ignore."

## d) Deep language questions (C++)

**18. Where does RAII show up in this codebase, concretely?**
Every resource here is already RAII by construction via standard library types —
`std::ifstream` in `json_loader.cpp`'s `LoadJsonFile` closes the file automatically on
scope exit (including on every early-return path, like the `!in` check), and every
`nlohmann::json`, `std::string`, and `std::vector` manages its own heap memory. There's
no manual `new`/`delete`, no raw owning pointer, anywhere in this codebase — which is
also why there's nothing interesting to say about a custom destructor here; the
standard library types already did the RAII work.

**19. Explain the move semantics in `policy.cpp`'s `FromJson` — where does a move
actually happen and why does it matter?**
`policy.rules_.push_back(std::move(rule))` moves the `Rule` struct (which owns a
`PointerSegments` — a `std::vector<std::string>`) into the vector instead of copying
it. Without the `std::move`, `push_back` would copy-construct, which for a
`vector<string>` means allocating a new backing array and copying every string's
contents — wasted work since `rule` is a local about to go out of scope anyway. The
move instead just transfers the existing heap allocation's ownership (pointer swap),
which is O(1) regardless of how many path segments the rule's glob has.

**20. Why does `ValidationError`/`DiffEntry` hold `nlohmann::json` by value instead of
by reference or pointer?**
Because the whole `std::vector<DiffEntry>`/`std::vector<ValidationError>` outlives the
`old_value`/`new_value`/`schema`/`value` arguments' original call stack — `DiffJson`
and `ValidateAgainstSchema` return their result vectors up to `main.cpp`, by which
point the original `LoadResult`s may or may not still be in scope depending on
control flow. Storing `nlohmann::json` by value means each `DiffEntry` owns its own
copy of the relevant subtree and has no dangling-reference risk, at the cost of some
copying for large values — an acceptable trade for a config-diffing tool where configs
are kilobytes, not gigabytes.

**21. What's the complexity/ownership story for `nlohmann::json::items()` used in
`diff.cpp` and `schema.cpp`?**
`.items()` returns an iteration adapter over the underlying container (a `std::map` for
object types, by this project's choice of `nlohmann::json` over `ordered_json` — see
Q13) — it doesn't copy the data, each `[key, value]` in a range-based `for` is a
reference into the original JSON object. That's why `diff.cpp`'s key-collection loop
(`for (const auto& [k, v] : old_value.items()) { (void)v; keys.insert(k); }`) explicitly
discards `v` with `(void)v` rather than binding only `k` — structured bindings on
`.items()`'s `iterator::value_type` require binding both or using `.key()`/`.value()`
directly; I chose the structured-binding form for readability and silenced the unused
warning explicitly rather than switching idiom, since `-Wall -Wextra -Werror` would
otherwise fail the build on the unused variable.

**22. Why does `schema.cpp`'s `MatchesTypeName` take `const nlohmann::json&` and
`const std::string&` and return `bool`, rather than being a method on some `Schema`
class?**
Because it's a pure function with no state — it doesn't need access to anything beyond
its two arguments, and there's no `Schema` class in this design at all (the schema is
just a `const nlohmann::json&` passed straight through `ValidateNode`'s recursion).
Wrapping a stateless pure function in a class would be ceremony without benefit; a
free function in an anonymous namespace (so it's not part of the public API,
`schema.cpp`'s `namespace { ... }`) is the simplest correct shape.

**23. Explain exceptions vs. error codes in this codebase — where did you use which,
and why?**
Two different error-reporting styles, deliberately: `json_loader.cpp` and the
validate/diff pipelines use a result-struct pattern (`LoadResult`, `vector<
ValidationError>`, `vector<DiffEntry>`) — explicit, inspectable, and appropriate
because "the config doesn't match the schema" or "the JSON file doesn't parse" are
*expected*, routine outcomes a CLI tool needs to report cleanly, not crash on.
`policy.cpp`'s `SeverityPolicy::FromJson` and `SeverityFromString`, by contrast, throw
`std::invalid_argument` for a genuinely malformed policy file (missing "path"/
"severity" keys, an unrecognized severity string) — these are caught in `main.cpp`'s
`RunDiff` with a `try`/`catch` around the one call site, which is also where I'd want a
precise, non-swallowed error message printed before exiting 3. I used exceptions there
specifically because the alternative (threading another result-struct through a
constructor-like static factory function) would be more boilerplate than the one
genuinely "this should never happen in a well-formed policy file" case warrants.

**24. What would break if `DiffEntry`'s `old_value`/`new_value` were `nlohmann::json*`
instead of `nlohmann::json`?**
`DiffNode`'s `Added`/`Removed` branches construct entries from temporaries and
sub-object references (`old_value.at(key)`, `new_value.at(i)`) that are only valid as
long as the original `old_value`/`new_value` trees passed into `DiffJson` stay alive.
Taking pointers would make every `DiffEntry` a dangling-pointer risk the moment the
caller's `LoadResult`s go out of scope — exactly the kind of subtle use-after-free
that ASan is built to catch, and exactly why I didn't design it that way in the first
place (verified it never comes up by running the full test suite under ASan — see
Testing, Q's in section g).

**25. Does this code touch undefined behavior anywhere non-obvious, and how did you
verify it doesn't?**
The two riskiest spots were `ByteOffsetToLineCol`'s offset clamping (Q7 — unclamped
would be an out-of-bounds read) and `main.cpp`'s original double-increment bug in
`ParseFlags` (which the compiler itself caught as `-Wfor-loop-analysis`, not a runtime
tool). Beyond what the compiler caught, I ran the entire 43-test GoogleTest suite under
both AddressSanitizer and UndefinedBehaviorSanitizer (`ENABLE_ASAN`/`ENABLE_UBSAN`
CMake options) with zero findings in my own code (the one non-fatal `-Wcharacter-
conversion` warning that shows up during the build is inside GoogleTest's own source,
not mine — see Q31).

## e) OS / systems concepts

**26. This project doesn't fork, thread, or open sockets. What OS-level concepts does
it still touch?**
Filesystem I/O (`std::ifstream` in `json_loader.cpp`, reading the whole file into a
`std::ostringstream` buffer via `rdbuf()`) and process exit codes (`main`'s return
value, which is what makes this tool scriptable in CI — `if config-validator-diff diff
...; then ...` branches on exactly the codes in the README's exit-code table). That's
intentionally the whole OS surface area — a config validator/differ has no reason to
need more than "read some files, report a result via exit code."

**27. Why read the entire file into memory (`buf << in.rdbuf()`) instead of streaming
it through `nlohmann::json::parse` directly from the `ifstream`?**
Two reasons. First, `nlohmann::json::parse` *can* take a stream directly, but then a
parse error's reported byte offset refers to a position in a stream I no longer have
buffered to scan back through for line/column conversion — I'd have to re-read the
file a second time to compute `ByteOffsetToLineCol`, which is strictly worse than
reading once. Second, config files are realistically kilobytes, not gigabytes — the
"load it all into one `std::string`" approach has no practical memory concern at the
scale this tool is meant for, and buys simpler, single-pass error reporting.

**28. What happens to open file descriptors if `LoadJsonFile` returns early on the
`!in` check (file doesn't exist)?**
Nothing to clean up — `std::ifstream in(path, ...)` that fails to open never actually
acquires a live file descriptor from the OS in the first place (the constructor sets
the stream's fail bit instead), so there's no fd leak to worry about on that path.
On the success path, `in`'s destructor (RAII, see Q18) closes the fd when `in` goes
out of scope at the end of `LoadJsonFile`, regardless of which return statement is
taken.

## f) Concurrency, correctness, edge cases

**29. Is there any shared mutable state or concurrency in this codebase?**
No — this is a single-threaded, single-pass CLI tool: load inputs, compute a result,
print it, exit. There's no shared state between "requests" because there's only ever
one invocation per process. This is also why there's no ThreadSanitizer build for this
project (see Q32) — there's nothing for TSan to find.

**30. Walk through exactly what happens if `--old` and `--new` point at the same
file.**
`DiffJson` compares the parsed value to itself; since `old_value == new_value` is true
at the root immediately, `DiffNode`'s fast-exit check returns with zero entries before
any recursion happens. The CLI then reports "No differences found" and exits 0 — this
isn't special-cased anywhere, it falls out naturally from the equality check being the
very first thing `DiffNode` does.

**31. What happens if a severity-policy rule's glob has a different number of segments
than any path that will ever occur in the diff (e.g. too specific or too shallow)?**
It simply never matches — `PointerMatchesGlob` requires exact segment-count equality
(`path.size() != glob.size()` short-circuits to `false`), so an overly-specific or
overly-shallow rule is inert rather than causing a crash or a wrong match. This is a
real sharp edge worth knowing about operationally: a policy rule for `/a/b` will never
match a diff at `/a/b/c`, even though a human reading the policy file might expect
"everything under `/a/b`" semantics — the glob syntax here is exact-depth-match only
(documented in `json_pointer.hpp`'s doc comment on `PointerMatchesGlob`: "there is no
'**' ... in this subset").

**32. Why is there no ThreadSanitizer build for this project, given the global rule
mentions it for multithreaded projects?**
Because this project has no threads — it's a single-pass, single-threaded CLI (see
Q29). TSan is reserved for the genuinely concurrent projects in this portfolio
(`http-proxy-server`'s thread pool, specifically) where there's shared mutable state
across threads to actually find races in.

## g) Testing, sanitizers, CI, benchmarking

**33. Why does the test suite almost never touch the filesystem (only one test does)?**
Because `ParseJsonText` (operating on an in-memory `std::string`) and `LoadJsonFile`
(the thin filesystem wrapper around it) are factored apart specifically so that 42 of
the 43 tests can exercise all the real logic — parsing, schema validation, diffing,
policy classification — without touching disk at all. The one filesystem test
(`JsonLoader.MissingFileIsIoError`) exists specifically to verify the one piece of
behavior that *can't* be tested any other way: what happens when `std::ifstream`
genuinely fails to open a path. This split keeps the suite fast (well under a second
for all 43 cases) and immune to filesystem flakiness (permissions, tmp-dir cleanup
races) for everything except that one deliberately-scoped case.

**34. Why 43 tests across 5 files instead of one big test file?**
Each file maps 1:1 to a module (`test_json_pointer.cpp` ↔ `json_pointer.cpp`, etc.) —
when a module's behavior changes, there's exactly one test file to update, and a
failing test's filename alone tells you which module broke without reading the test
body. `tests/CMakeLists.txt` builds them all into a single `cvd_tests` binary (one
link step, `gtest_discover_tests` for CTest integration) — the module split is a source
organization choice, not a build-performance one.

**35. Why does `tests/CMakeLists.txt` apply `CVD_WARNING_FLAGS` explicitly to
`cvd_tests` instead of inheriting them from a global `add_compile_options`?**
Because I deliberately removed the global `add_compile_options(-Wall -Wextra
-Wpedantic -Werror)` from the top-level `CMakeLists.txt` after discovering it broke the
build — GoogleTest's own source (`gtest-printers.h`) trips `-Wcharacter-conversion` on
AppleClang, and a *global* `-Werror` would fail compiling third-party code I don't
control. Scoping the strict flags to `target_compile_options` on specifically
`cvd_core`, `config-validator-diff`, and `cvd_tests` means my own code stays held to
the strict standard while GoogleTest's library targets (`gtest`, `gtest_main`, `gmock`,
etc., built by their own CMakeLists before mine ever sets a flag on them) compile with
whatever warning level they shipped with.

**36. Walk me through the exact build failure you hit with GoogleTest, and why it
wasn't `-Werror`'s fault.**
`gtest-printers.h:524` does `PrintTo(ImplicitCast_<char32_t>(c), os)` where `c` is a
`char8_t` — an implicit narrowing-adjacent conversion that AppleClang flags under
`-Wcharacter-conversion`. With my original global `add_compile_options`, this became a
hard build failure the moment Ninja got to compiling `gtest-all.cc`, even though I
never wrote that line and have no ability to fix it without patching GoogleTest itself.
It's correctly GoogleTest's (or Clang's increasing strictness's) problem, not a bug in
my code — and the project rule "relax only for third-party code" is exactly the
escape hatch for this, which is why I moved the strict flags to `target_compile_options`
scoped to my own targets only, rather than, say, adding a blanket `-Wno-character-
conversion` that would have also silently hidden that class of bug in my *own* code if
it ever occurred.

**37. Why pin exact `URL_HASH` values for the FetchContent dependencies instead of just
using `GIT_TAG`?**
A `URL` + `URL_HASH` download is verified byte-for-byte against a known SHA256 before
CMake trusts it — if GitHub ever served different bytes for the same release
tarball URL (compromised CDN, re-tagged release, etc.), the hash check fails loudly
instead of silently building against different code than I tested against. I actually
hit this personally during setup: I fat-fingered the hash two different ways (dropped
a trailing character when editing the file, and separately miscounted expected length)
and CMake's "Hash mismatch, removing..." message caught both immediately rather than
silently proceeding — exactly the failure mode this mechanism exists to prevent.

**38. What's the actual provenance of the pinned hashes in `CMakeLists.txt` — did you
compute them yourself or copy them from somewhere?**
I downloaded both release tarballs directly (`curl -sL -o ... <release URL>`) and ran
`shasum -a 256` on the local files myself, rather than trusting a hash I didn't
independently verify — that's also how I caught my own copy-paste truncation bug (Q37)
immediately: the hash CMake reported as "actual" during the failed build matched what
`shasum` had printed originally, which told me the download was fine and my transcribed
`URL_HASH` in the CMakeLists was the thing that was wrong.

**39. Why doesn't `build_and_test.sh` run a benchmark step, when other projects in this
portfolio have one?**
Because this tool's performance characteristics are dominated by JSON parsing (which
is nlohmann's problem, not mine to re-benchmark) and simple linear tree walks over
realistically kilobyte-sized config files — there's no interesting performance
question here analogous to, say, `custom-memory-allocator`'s allocation strategies or
`tensor-graph-engine`'s matmul blocking. Inventing a benchmark for a tool that's
I/O-and-parse-bound at a scale where that's imperceptible would produce numbers that
don't tell anyone anything real, which the project rules explicitly ask me not to do
("NEVER invent numbers").

## h) Real debugging stories

**40. Tell me about a real bug you hit in this project and how you found it.**
The `ParseFlags` double-increment: my first version used a `for (int i = start; i <
argc; i++)` loop and *also* incremented `i` manually inside the body to skip a flag's
value. I didn't catch this by testing — I caught it because the build itself failed:
AppleClang's `-Wfor-loop-analysis` flagged "variable 'i' is incremented both in the
loop header and in the loop body" as an error (since `-Werror` was on), pointing at
the exact two lines. The fix was switching to a `while` loop with a single `i += 2`
per flag/value pair, which is also clearer about intent (each iteration consumes
exactly one flag-value pair) than the original for-loop-plus-manual-increment ever
was.

**41. Tell me about a build/dependency bug, not a logic bug.**
The `URL_HASH` mismatch (Q37/Q38) — I'd transcribed a SHA256 from a `curl | shasum`
command's output into the CMakeLists.txt by hand and dropped the trailing character
once. The build failed immediately and loudly on the very first configure step with
CMake's own "Hash mismatch" message showing both the expected and actual hash side by
side, which made the discrepancy (a missing final `d`) visually obvious the moment I
compared them. This is actually a case where "the tool caught my mistake before it
could cause a silent problem" — if `URL_HASH` verification didn't exist, a wrong hash
would simply never be checked, and I'd have had no signal that I'd mistyped it.

**42. Tell me about a warning (not an error) you decided to leave alone, and why that
was the right call.**
The `-Wcharacter-conversion` warning inside GoogleTest's `gtest-printers.h` (Q36) — it
still prints during every build (since I only removed `-Werror`'s *fatal* behavior for
third-party code, not the warning's visibility), and I left it there rather than
suppressing it with a pragma or a `-Wno-character-conversion` flag anywhere. Reasoning:
it's a real question I can't fully verify is harmless without auditing GoogleTest's own
printer internals, and since it's not my code and not blocking anything, the honest
move is to let it stay visible (so anyone running the build sees it and can judge for
themselves) rather than hiding it to make the build log look cleaner than the actual
situation.

## i) Scaling / production follow-ups

**43. How would you make this handle gigabyte-sized config files?**
I wouldn't, without rethinking the architecture — `LoadJsonFile` reads the whole file
into one `std::string` and `nlohmann::json::parse` builds the whole DOM in memory,
which is the right trade-off for realistic config files (KBs) but doesn't scale to GBs.
For that scale I'd look at a SAX-style streaming parser (nlohmann supports one) that
validates/diffs incrementally without materializing the whole tree — but that's a
different enough architecture (no more "just walk the `nlohmann::json` tree
recursively") that it's really a different project, not an incremental change.

**44. What would you need to add to call this "production ready" for a real
config-management pipeline?**
`additionalProperties: false` support (Q14/README Future work) is the most commonly
missing piece — "reject unknown keys" is extremely common in real schema use and I
scoped it out deliberately for this version. I'd also want `$ref` for schema reuse
across multiple config types that share common substructures, and probably a
`--strict` mode that treats schema *warnings* (not just violations) as failures for CI
gating purposes.

**45. How would this generalize to validating/diffing YAML or TOML configs instead of
JSON?**
The core validation/diff logic (`schema.cpp`, `diff.cpp`) operates entirely on
`nlohmann::json` values and knows nothing about JSON *syntax* specifically — only
`json_loader.cpp` is JSON-syntax-specific. Supporting YAML would mean writing a
YAML-to-`nlohmann::json`-tree loader (several YAML libraries can target this) and
otherwise reusing every other module unchanged — which is a nice validation that the
"load → generic JSON tree → validate/diff on the tree" layering was the right
separation of concerns.

## j) Authorship cross-questions

**46. Did you write every line, or generate it?**
I used AI-assisted tooling throughout, but the schema/diff/policy semantics, the exit
code scheme, and the specific bugs I found and fixed (Q40, Q41) are things I can
explain and defend in detail, which is the bar I hold myself to. Ask me to trace
through what happens when `/a/*/b` is checked against path `/a/5/b/c` (answer: it
doesn't match — different segment counts, see Q31) and I can do that live without
looking at the source.

**47. If I asked you to add `additionalProperties: false` support right now, where
would you start?**
In `schema.cpp`'s `ValidateNode`, in the same block that currently handles
`properties`/`required` — I'd check `schema.contains("additionalProperties") &&
schema.at("additionalProperties") == false`, then after validating known properties,
iterate `value.items()` and flag any key not present in `schema["properties"]` as an
error at that key's path. The main design question is the error message/path
convention — I'd follow the existing pattern of attaching the error to the offending
property's own path (e.g. `/unexpected_field`), consistent with how `required`
violations are reported.

**48. What's the one part of this codebase you'd rewrite if you had another week?**
The array-diff semantics (Q15) — not because the current index-based approach is
wrong, but because I'd want to offer an *opt-in* LCS-based mode for callers who know
their arrays contain objects with stable identity (like a `"name"` or `"id"` field) and
want insert/delete detected as single entries. That's a genuinely useful mode I scoped
out for time, not because it's not valuable.

**49. What does `schema.cpp`'s `SchemaTypeNames` do with a `"type"` field that's
neither a string nor an array?**
It returns an empty vector — silently. Looking at `SchemaTypeNames`: if `t.is_string()`
or `t.is_array()` neither match (e.g. the schema author wrote `"type": 5` by mistake),
the function falls through to returning `names` unmodified (empty), and
`ValidateNode`'s `if (!type_names.empty())` guard then skips type checking entirely for
that node — meaning a malformed schema's `type` field is treated as "no type
constraint" rather than raising a schema-authoring error. That's a real gap I'd flag
rather than claim is intentional: a schema linter/validator-for-schemas would be the
right fix, out of scope for what this project asked for.

**50. Why does `ValidateNode` check `schema.contains("properties") ||
schema.contains("required")` as one combined condition instead of two separate
blocks?**
Because both imply the same precondition — "this node's value must be an object" — and
I wanted that check (and its early-return on failure) written once, not duplicated
with the risk of the two copies drifting apart over time. A schema with `required` but
no `properties` (valid: "must have these keys, I don't care about validating their
contents") and one with `properties` but no `required` (valid: "if these keys exist,
validate them, none are mandatory") both need the "is this even an object" guard
before anything else happens.

**51. What's the exact behavior if a schema has `"minimum": 10` on a node whose value
turns out to be a string, not a number?**
Nothing happens — the `if (value.is_number())` guard around the entire minimum/maximum
block in `ValidateNode` means non-numeric values skip that check silently. This is
deliberate, not an oversight: if `"type": "number"` was also specified on that schema
node, the type mismatch is already caught and reported earlier (with an early return),
so by the time the code reaches the minimum/maximum block, either the value really is
numeric, or there was no `"type"` constraint in the schema at all — in which case
"minimum doesn't apply to non-numbers" is the only sensible behavior, not an error.

**52. Why does `DiffJson`'s default parameter for `ignore_globs` use `= {}` (an empty
vector) rather than making it a required argument?**
Because the overwhelming common case — comparing two configs with no ignore rules at
all — shouldn't force every call site to pass an empty vector explicitly. It also
keeps `test_diff.cpp`'s simpler tests (the ones not testing ignore behavior at all)
terse: `DiffJson(old_v, new_v)` reads cleanly without a trailing `{}` that would
otherwise raise the question "why is there an empty list argument here."

**53. In `report.cpp`'s `RenderDiffJson`, why does an `Added` entry omit the `"old"`
key entirely rather than setting it to JSON `null`?**
Because `null` is a legitimate JSON value a config could actually contain — if I used
`null` as the "this field doesn't apply" sentinel, a consumer of the JSON report
couldn't distinguish "this was Added, so there's no old value" from "the old value
was genuinely `null`." Omitting the key entirely (`if (entry.kind != DiffKind::Added)
{ item["old"] = entry.old_value; }`) is unambiguous: the key's presence itself encodes
whether an old/new value exists, independent of what that value's own content is.

**54. What's `JsonTypeName`'s purpose in `schema.cpp`, and why is there a separate
`MatchesTypeName`?**
They're inverses used for different jobs. `MatchesTypeName(value, type_name)` answers
"does this value satisfy this specific named type" — used to check each candidate in
a possibly-multi-type `"type"` array. `JsonTypeName(value)` answers "what type is this
value, in this schema's vocabulary" — used purely for building a human-readable error
message ("expected type string, got integer"). Keeping them separate rather than
deriving one from the other avoids a subtle trap: `JsonTypeName` has to pick exactly
one name per value (preferring `"integer"` over `"number"` when both would technically
apply), while `MatchesTypeName` has to check against a name the *schema author* chose,
which doesn't need that same precedence logic.

**55. Why does `JsonTypeName` check `is_number_integer()` before `is_number()`?**
Because every integer-valued JSON number also satisfies `is_number()` (integer is a
subtype of number), so checking `is_number()` first would mean an integer literal like
`5` always gets reported as `"number"` in error messages, which is less precise and
less useful than `"integer"` for a schema author trying to understand exactly what
went wrong. Order matters here specifically because the checks aren't mutually
exclusive.

**56. How does `std::regex_search` (used for `pattern`) differ from
`std::regex_match`, and why does that choice matter for schema semantics?**
`regex_match` requires the *entire* string to match the pattern; `regex_search` finds
a match *anywhere* in the string. JSON Schema's own `pattern` keyword is specified to
use search (substring) semantics, not full-match — so `{"pattern": "abc"}` matches any
string containing "abc" anywhere, not just the string "abc" itself. Using
`regex_match` here would silently diverge from how every real JSON Schema validator
behaves, surprising anyone who's used `pattern` before and expects to need explicit
`^`/`$` anchors for full-string matching (which is exactly how you opt into that
behavior with `regex_search` too — same as real JSON Schema).

**57. What happens if a schema's `"pattern"` is not valid regex syntax?**
`ValidateNode` wraps the `std::regex re(pattern)` construction in a `try`/`catch` for
`std::regex_error`, and on failure appends a validation error at that node's path
saying the pattern itself isn't a valid regular expression — rather than letting the
exception propagate uncaught and crash the whole validation run over one bad schema
node. This means one malformed `pattern` in a large schema doesn't prevent every
other field from still being validated and reported.

## e) OS / systems concepts (continued)

**58. Why doesn't this project need to worry about file encoding (UTF-8 vs. UTF-16,
BOM handling)?**
`nlohmann::json::parse` assumes UTF-8 input (the JSON spec itself mandates Unicode,
and UTF-8 is the de facto universal encoding for JSON on disk) and will raise a parse
error on invalid UTF-8 byte sequences, which flows through the same `ParseError`
path and line/column reporting as any other malformed JSON — there's no special
handling needed in `json_loader.cpp` because nlohmann already does the validation
and I just need to surface its error. A byte-order-mark (BOM) at the start of a file
would similarly surface as a parse error at line 1, column 1, rather than being
silently stripped — which I'd consider a legitimate rough edge if someone fed this
tool a BOM-prefixed file from certain Windows editors, but it's not a case I added
special handling for since it's outside the stated scope.

**59. Does this tool ever need to worry about symlinks or special files when reading
its input paths?**
`std::ifstream` opens whatever the path resolves to — if it's a symlink, the OS
transparently follows it, same as any other `open()`-based tool; if it points at a
FIFO or device file instead of a regular file, `rdbuf()`'s read would either block or
behave per that special file's own semantics, which isn't something this tool
specifically guards against. This is a deliberate non-issue rather than an oversight:
unlike `duplicate-file-analyzer` elsewhere in this portfolio (which explicitly has a
documented symlink policy because following symlinks during a *recursive directory
scan* risks infinite loops), this tool only ever opens exactly the file paths the user
passed on the command line — there's no directory traversal here that symlink cycles
could affect.

## f) Concurrency, correctness, edge cases (continued)

**60. What happens if `--old` and `--new` (or `--schema` and `--config`) are swapped by
mistake on the command line?**
For `validate`, swapping `--schema`/`--config` means the tool tries to validate the
real schema file as if it were a config, against the real config file treated as a
schema — in practice this usually still "succeeds" in a confusing way, since
`ValidateAgainstSchema` on a schema-shaped object against an arbitrary "schema"
(actually your config) will often find few or no matching constraints to violate,
producing a false "Config is valid." This is a real usability sharp edge I'd flag:
the tool has no way to detect "this doesn't look like a schema" because schemas and
configs are both just arbitrary JSON objects at the type level. For `diff`, swapping
`--old`/`--new` is harmless in the sense that the diff is still correct — it just
reports Added where it should say Removed and vice versa, which is why
`RenderDiffText`'s `+`/`-` prefixes always correspond consistently to the kind field
rather than assuming "old is always on the left."

**61. Is `DiffJson`'s output stable if called twice on the exact same two JSON
documents?**
Yes, deterministically — there's no randomness, no hash-based iteration order (object
key iteration order comes from `nlohmann::json`'s underlying `std::map`, which is
always sorted the same way for the same keys), and no time-of-day or environment
dependence anywhere in `diff.cpp`. Running `DiffJson(a, b)` a thousand times produces
byte-identical `DiffEntry` vectors every time, which is exactly the determinism
requirement this project was built against.

**62. What happens when the root of the document itself is not an object — e.g. the
whole config file is just a JSON array, or a bare number?**
`ValidateAgainstSchema` and `DiffJson` both start their recursion at the root with an
empty `PointerSegments` path, and neither `ValidateNode` nor `DiffNode` assumes the
root is an object anywhere — `ValidateNode` only requires "is an object" when the
*schema* specifically has `properties`/`required`, and `DiffNode` branches on whichever
type the value actually is (object, array, or scalar) at every level including the
root. A top-level array config, or even a schema that's just `{"type": "number"}`
applied to a bare numeric "config," both work correctly and are implicitly covered by
every test that happens to pass a non-object as the top-level `value` (e.g.
`Schema.WrongTypeReported` passes a bare `json(5)` as the value with no object
wrapper).

**63. What's the worst-case behavior for a maliciously deep/recursive JSON input (deep
nesting attack)?**
Both `ValidateNode` and `DiffNode` are plain recursive functions with recursion depth
equal to the JSON document's nesting depth — an attacker-supplied config with, say,
100,000 levels of nested objects could exhaust the stack and crash the process (a
stack overflow, not a clean error). This is a real, un-mitigated limitation: I didn't
add an explicit recursion-depth limit anywhere. For a tool that only ever processes
configs the user explicitly points it at (not, say, a network-facing service parsing
untrusted input automatically), I judged this an acceptable scope boundary, but it's
worth being honest that it's a real gap, not something defended against.

## g) Testing, sanitizers, CI, benchmarking (continued)

**64. Why does `tests/CMakeLists.txt` use `gtest_discover_tests` instead of manually
listing every `TEST()` as a separate `add_test()` call?**
`gtest_discover_tests` (from CMake's bundled `GoogleTest` module) runs the built test
binary with `--gtest_list_tests` at build time and automatically registers each
individual `TEST()`/`TEST_F()` as its own CTest entry — which is why `ctest
--test-dir build --output-on-failure` reports 43 separate named tests
(`Schema.MissingRequiredKeyReportsPointerPath`, etc.) instead of one monolithic
"cvd_tests passed/failed." Manually maintaining 43 `add_test()` calls in lockstep with
the actual `TEST()` macros in five different `.cpp` files would be exactly the kind of
two-places-to-keep-in-sync problem that's guaranteed to drift.

**65. How would you add a regression test for the `ParseFlags` double-increment bug
specifically (Q40), given that bug was caught at compile time, not by a test?**
I'd add a `main.cpp`-level test that isn't currently part of the GoogleTest suite at
all — right now `main.cpp`'s CLI parsing isn't unit-tested, only exercised by hand
(see the README's demo walkthrough). If I were to add coverage, I'd factor
`ParseFlags` out so it's independently testable (it technically already is a free
function, just not currently linked into `cvd_core` or exercised by any `TEST()`), and
add cases like "flag with no trailing value returns false" and "three flag/value
pairs in a row all get consumed, not just the first" — the latter being exactly the
shape of bug a double-increment would reintroduce silently.

**66. Why does the CI workflow run a "CLI smoke test" step in addition to `ctest`?**
Because the 43 GoogleTest cases exercise the library (`cvd_core`) directly via C++
function calls — none of them invoke the actual `config-validator-diff` executable
with real command-line arguments the way a user would. The CI smoke test step (running
`./build/config-validator-diff validate ...` and `diff ...` against the `testdata/`
fixtures) is the only place that exercises `main.cpp`'s argument parsing and
exit-code logic end-to-end, which is a real gap in the unit test suite (see Q65) that
this step partially, but not fully, covers — it only verifies "doesn't crash and
produces some output," not "the exit code is exactly right," since CI steps fail on
nonzero exit by default and both smoke-test invocations are expected to succeed
(exit 0).

## h) Real debugging stories (continued)

**67. Walk through the exact sequence of the hash-mismatch debugging session from
start to finish.**
First configure attempt failed with CMake reporting "SHA256 hash ... does not match
expected value," printing both the expected and actual hashes. I compared them
character by character and found the expected one I'd written was one character
shorter than the actual — I'd dropped the trailing `d` when copy-pasting into the
`Edit` tool call. I went back to the original `curl | shasum -a 256` output and used
`awk '{print $1, length($1)}'` to print both the hash *and* its length explicitly,
specifically so I could visually confirm 64 characters (the correct SHA256 hex length)
before touching the CMakeLists again — a lesson from the first mistake: don't just
eyeball a 64-character hex string, count it.

**68. Why did you decide to actually download and hash the dependencies yourself
rather than trusting a hash from memory or documentation?**
Because a wrong hash in either direction is a real risk: too permissive (no hash, or
skip verification) means a compromised or mirrored source could silently substitute
different code; a hash I half-remembered or guessed at could be wrong in a way that
either falsely rejects the legitimate file (annoying but safe) or, far worse, happens
to collide with a *different* malicious file (astronomically unlikely for SHA256, but
the discipline of "actually measure it, don't guess" is the same one I want to apply
whether the risk is astronomically unlikely or not).

## i) Scaling / production follow-ups (continued)

**69. If this needed to run as a long-lived service (e.g. a webhook validating
configs on every PR) instead of a one-shot CLI, what would change?**
The core `cvd_core` library (schema/diff/policy/report) wouldn't need to change at
all — it's already a pure, stateless library with no global mutable state, which is
exactly what you'd want to call repeatedly from a long-lived process without
restarting. What would change is `main.cpp`: instead of parsing `argv` once and
exiting, you'd want an HTTP handler (or similar) that accepts schema/config payloads
per-request and returns the same `RenderValidationJson`/`RenderDiffJson` output as an
HTTP response body — the "load inputs, compute a result, render it" shape stays
identical, only the input/output transport changes.

**70. How would you add a `--strict` mode that fails CI on `warn`-severity diffs, not
just `critical`?**
I'd add a `--fail-on info|warn|critical` flag to the `diff` subcommand, parsed in
`RunDiff` alongside the existing flags, and change the final `return entries.empty() ?
kExitOk : kExitDiffFound;` to additionally check whether *any* entry's classified
severity (via `policy.Classify`) is at or above the requested threshold — entries
below the threshold would still be reported (for visibility) but wouldn't by
themselves force exit 2. This is a natural extension of the existing severity
machinery, not a new subsystem.

## j) Authorship cross-questions (continued)

**71. If I asked you to explain exactly why `Schema.ArrayItemErrorPathIncludesIndex`
expects `/1` and not `/items/1` or something else, could you?**
Yes — the test schema is `{"type": "array", "items": {"type": "integer"}}` applied
directly to the array value `[1, "bad", 3]`, with no wrapping object or `"items"` key
in the *data* (that's a schema keyword, not a data structure). `ValidateNode` is
called at the array's own root with an empty path, so when it iterates `items` (the
JSON Schema keyword) against each array element via `AppendIndex(path, i)`, the
resulting path for the second element (index 1, the string `"bad"`) is simply `/1` —
there's no `/items/` segment in the *path* because `items` only appears in the
*schema*, not as a literal key in the data being validated.

**72. What would you say if I claimed this project's determinism guarantee is
untested?**
I'd push back with the specific test: `Diff.DeterministicKeyOrderingRegardlessOfInsertionOrder`
in `test_diff.cpp` constructs two JSON objects with keys in the *opposite* insertion
order on each side (`{"z":1,"a":1}` vs. `{"a":2,"z":2}`) and asserts the resulting
diff entries come out in alphabetical path order (`/a` before `/z`) regardless — that
test would fail immediately if I switched to `ordered_json` or introduced any
insertion-order-dependent iteration anywhere in `DiffNode`.

## k) Cheat sheet — 15 facts to memorize

1. Schema subset: `type` (incl. any-of via array, and `integer` vs `number`
   distinguishing JSON literal `5` from `5.0`), `required`, `properties`, `items`/
   `minItems`/`maxItems`, `minimum`/`maximum`, `enum`, `pattern`. No `$ref`, no
   composition, no `additionalProperties`.
2. JSON Pointer paths are `std::vector<std::string>` (`PointerSegments`) throughout;
   escaping (`~0`/`~1`) only happens at final render (`PointerToString`).
3. Parse errors get 1-based line/column via `ByteOffsetToLineCol`, computed by
   scanning the original source text — not nlohmann's raw byte offset.
4. Validation collects *every* error in one pass (no fail-fast), except a type
   mismatch short-circuits further checks on that same node.
5. Diff fast-exits on `old_value == new_value`; objects visit the sorted union of
   both sides' keys; arrays compare by index position (documented, not LCS).
6. Ignore rules and severity policy share one glob syntax: single `*` per segment,
   exact segment-count match required, no `**`.
7. Default severity is `critical`, not `info` — unclassified changes are never
   silently downgraded.
8. Exit codes: `validate` 0/1/3 (1 = schema violation **or malformed config JSON**);
   `diff` 0/2/3 (3 = any load failure for any input file, including malformed JSON).
9. `nlohmann::json` (not `ordered_json`) is used specifically because its
   `std::map`-backed objects give deterministic sorted iteration for free.
10. No silent type coercion anywhere: string `"5"` ≠ number, float literal `5.0` ≠
    integer type.
11. Strict warnings (`-Wall -Wextra -Wpedantic -Werror`) are scoped via
    `target_compile_options` to `cvd_core`/`config-validator-diff`/`cvd_tests` only —
    not global — specifically because GoogleTest's own source trips
    `-Wcharacter-conversion` and that's not mine to fix.
12. FetchContent deps are pinned by `URL` + `URL_HASH` (SHA256), not `GIT_TAG` —
    nlohmann/json v3.11.3, GoogleTest v1.15.2 — both hashes independently verified via
    `curl | shasum -a 256`, not copied from a third party.
13. Only one test touches the filesystem (`JsonLoader.MissingFileIsIoError`); the
    other 42 of 43 GoogleTest cases parse in-memory strings for speed and determinism.
14. Single-threaded, no concurrency, no sockets — the only OS surface area is
    `std::ifstream` file reads and the process exit code.
15. All 43 tests run three times by `build_and_test.sh`: plain Debug, ASan, UBSan —
    zero findings in my own code under either sanitizer.
