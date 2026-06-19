# Contributing to cpp-MQTT

## Developer Certificate of Origin (DCO)

Every commit MUST carry a DCO sign-off:

```
Signed-off-by: Your Name <your@email.com>
```

Add it with `git commit -s` or manually in the commit message.

## Branch workflow

1. `git checkout main && git pull`
2. `git checkout -b feat/<scope>` or `fix/<scope>`
3. Implement, add tests, update requirements if needed.
4. Build and test: `cmake -B build && cmake --build build --parallel && ctest --test-dir build`
5. `git commit -s` with descriptive message.
6. `git push -u origin <branch>` and open a PR targeting `main`.
7. All CI checks must be green before merge.

## Requirements traceability

Every new behaviour must be traceable:

- Add a requirement to `requirements/requirements.json` (append; never renumber).
- Annotate the implementation with `// fusa:req REQ-MQTT-NNN`.
- Annotate the test with `// fusa:test REQ-MQTT-NNN`.

## Pull request checklist

- [ ] Feature implemented
- [ ] Tests added or updated (all 102+ pass)
- [ ] Requirements updated and annotated
- [ ] Documentation updated (README, CHANGELOG, ROADMAP)
- [ ] `cmake --build build && ctest --test-dir build` passes
- [ ] No new compiler warnings
- [ ] DCO sign-off present on every commit

## Code style

- C++17 minimum. No C extensions.
- Use `std::error_code` for error returns — no exceptions in public API (except `relay::parse_protocol`).
- Annotate all implementation with `// fusa:req` and all tests with `// fusa:test`.
- Format: 4-space indent, 100-column limit.
