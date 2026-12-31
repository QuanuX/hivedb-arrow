<div align="center">
  <a href="https://quanux.org/HiveDB"><img src="assets/hivedb-hero-terminal.svg" width="100%" alt="QuanuX HiveDB · Apache Arrow · Hand a verified snapshot to a research process."></a>
  <img src="assets/hivedb-pillars-matrix.svg" width="100%" alt="Source · 5,000 ticks · Retain the original order → Batch size · 2,048 rows · Bound each callback → Output · 3 Arrow batches · 2,048 + 2,048 + 904">
  <img src="assets/hivedb-formal-specs.svg" width="100%" alt="HiveDBArrow · HiveDB::arrow · CMake 3.31+   /   POSIX">
</div>

<div align="center">

# QuanuX HiveDB · Apache Arrow

**Can an analyst consume a session in bounded batches?**

[Worked example](#worked-example) · [Install](#rolling-install) · [Build from source](#build-from-source) · [HiveDB core](https://github.com/QuanuX/HiveDB) · [Downloads](https://quanux.org/HiveDB#install)

</div>

An Arrow consumer can work through a verified capture a batch at a time. Independent CPU buffers carry the original integer timestamps and arrival sequence into a research process. The producer keeps its receipt history with the original capture.

## Worked example

For a 5,000-tick snapshot and a 2,048-row limit, the visitor sees two full batches followed by 904 rows. Count observations without retaining all three batches.

```cpp
std::int64_t rows = 0;
hivedb::columnar::for_each_batch(snapshot, [&](const auto& batch) {
    rows += batch->num_rows();
}, 2048);
```

[Arrow schemas and batch visitors](plugins/include/hivedb/arrow.hpp) · Apache Arrow C++

Use `tick_reader` for a single-consumer pull stream. `to_arrow` and `from_arrow` own their converted results. Record payloads passed by `for_each_record` borrow the unchanged Arrow batch. Retain that batch or copy payloads that must outlive it. Check sequence continuity and capture identity across batches.

## Rolling install

This selection builds **HiveDBArrow 0.2.0** in the HiveDB rolling distribution. The RC4 bundle pairs the 0.2.0 extensions with the 0.1.0 native SDK. On Linux or macOS, provide CMake 3.31+, a C++26 toolchain and the [prerequisites below](#build-from-source).

```sh
conda create -n hivedb --override-channels -c QuanuX/label/rolling hivedb
conda activate hivedb
hive-plugins install --plugin arrow
```

The installer includes HiveDB dependencies. Supply external development libraries separately. Use the paths printed by the installer if your prefix or release changes. To select this frozen beta in a fresh environment, use `-c QuanuX/label/beta hivedb=0.2.0rc4` in place of the rolling channel and package above.

## Build from source

This component requires HiveDB 0.1.0 EXACT CONFIG, HiveDBPluginApi 0.2.0 EXACT CONFIG, Arrow CONFIG. Use `prerequisites` for the installed prefixes separated by semicolons and `prefix` for a new installation directory.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_PREFIX_PATH="$prerequisites"
cmake --build build --parallel
cmake --install build
```

Import the installed target in a project with an existing `review` executable.

```cmake
find_package(HiveDBArrow 0.2.0 EXACT CONFIG REQUIRED)
target_link_libraries(review PRIVATE HiveDB::arrow)
```

Keep this prefix separate from earlier combined HiveDBPlugins installations. Use a consistent core mode and compatible toolchain across linked packages.

## Ownership and license

**Copyright © 2026 QuanuX.** QuanuX develops and maintains HiveDB and does not accept outside contributions.

QuanuX licenses this component under the [GNU Affero General Public License, version 3 only](LICENSE) (`AGPL-3.0-only`). See [NOTICE](NOTICE) for attribution.
