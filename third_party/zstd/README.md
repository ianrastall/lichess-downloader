# Zstandard 1.5.6

`libzstd.dll` and `zstd.h` are unchanged from the official Windows package `zstd-v1.5.6-win64.zip` of <https://github.com/facebook/zstd/releases/tag/v1.5.6>, copied from this workstation. The DLL needs nothing but Windows. `libzstd.def` lists the functions used here; the build makes the import library from it.

| File | SHA-256 |
| --- | --- |
| `libzstd.dll` | `4d540a749823e5b8a6eb56deca5715150442d45f1e8863dd185fc31002b9b5d1` |
| `zstd.h` | `4fab9cf39160cd15fbd9fbc2fd637ee300002fa70e307f85e8a7e45c1e057906` |

The build checks the first. Used under the BSD licence, `installer/licences/Zstandard.txt`.
