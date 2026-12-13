# The Lain-Lang

PL Experiment Lain

Lain-Lang 是一个 Toy Language，WIP。

## Quick Start

### 冷启动（无现成 `lainc` 时，通过 `lainvm` + `lainc.lir`）
```bash
# Linux / macOS
clang -O3 -lpthread bootstrap/lainvm.c -o build/lainvm
./build/lainvm bootstrap/lainc.lir src/driver/cli.lain --target linux --out build/stage1.c
clang -std=c99 -O2 -lpthread build/stage1.c -o build/lainc
```

```powershell
# Windows (pwsh)
clang -O3 bootstrap/lainvm.c -o build/lainvm.exe
.\build\lainvm.exe bootstrap\lainc.lir src/driver/cli.lain --out build\stage1.c
clang -std=c99 -O2 -Wl,/STACK:16777216 build\stage1.c -o build\lainc.exe
```

### 日常构建与固定点验证
```powershell
.\build\lainc.exe build.lain --opt --out build\build_runner.c
clang -std=c99 -O2 build\build_runner.c -o build\build_runner.exe
.\build\build_runner.exe --verify --lir
```

2026 Jenway
