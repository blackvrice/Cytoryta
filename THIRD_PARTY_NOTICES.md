# Third-party notices

## Distributed in the Cytoryta libraries

None. The libraries contain only Cytoryta code. They link against **Axiontela** 0.1.0 (MIT, github.com/blackvrice/Axiontela), which is a separate package pinned in `cytoryta.lock.json`.

## Used only in tests (not installed)

- **doctest** — MIT — `tests/third_party/doctest/`
- **Genesyra (Sandbox) ECS sources** — compiled only for the oracle tests and baseline benchmarks, and only when `CYTORYTA_SANDBOX_DIR` points at a checkout of github.com/blackvrice/Sandbox. Nothing from it is copied into this repository or the package.
