# Contributing to Puck

Contributions are welcome!

## Development Setup

```bash
./bin/build
./bin/test -V
```

All C++ code compiles with `-Wall -Wextra` and C++17. Tests run headlessly using `QT_QPA_PLATFORM=offscreen` and do not mutate real desktop state.

## Important Rules

1. **Tests must pass (`./bin/test -V`)** — every behavioral change should include a unit test in `tests/puck_tests.cpp`.
2. **Translations stay in sync** — every `qsTr("...")` string in `src/` must exist in both `src/i18n/en.json` and `src/i18n/da.json` with zero unused keys (enforced automatically by `englishCatalogListsEveryString` and `catalogsMatchTheEnglishOne`).
3. **Never invoke a shell** — all subprocesses in `ActionRunner` must use explicit `argv` arrays via `QProcess` and validate untrusted inputs strictly.
4. **Never commit secrets or personal data** — keep `config.json`, API keys, personal hostnames/IPs, and database files out of commits.
5. **Visual verification** — for QML UI changes, verify layout at both `1060x700` and wide (`1600x900`) sizes before opening a pull request.
