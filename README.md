# Simulator

This repository contains a simulator core library and a small demo application.

## Build instructions

```sh
mkdir build
cd build
cmake ..
cmake --build . --config Release
```

On Windows with Visual Studio, you can also open the generated solution in `build`.

## Targets

- `simulator_core`: static library of the simulator implementation
- `simulator_demo`: small demo application that initializes the core and exercises the transport layer
