# Kijin

Kijin is an engine for **Cờ Long Phượng** (CLP), a 9×9 Vietnamese drop-and-stack game related to shogi. It is written in C++20, uses Python and PyTorch for its tooling and NNUE training, and speaks the `clp-ep 1` protocol used by ColongphuongGUI.

Status: under construction (rules core next).

## Layout
- `Kijinengine/engine/`: C++20 engine sources (CMake)
- `Kijinengine/build/`: build output folders (`build-msvc`, `build-clang`, `build-pgo`, ...)
- `tools/`: match runner, SPRT/SPSA, data generation, training, compute-window guard
- `ref/`: rules, protocol and mate-suite documents, plus reference referees used for cross-checking
- `reports/`: batch and milestone reports (Vietnamese); older reports in `reports/oldreport/`

Binaries, networks, training data and game records are not stored in this repository.

## License
GPL-3.0, see `LICENSE`.
