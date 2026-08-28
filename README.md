# msgpack23

A modern, header-only C++ library for MessagePack serialization and
deserialization.

> [!WARNING]
> **msgpack23 is currently under construction.**
>
> The API is undergoing active development and may change significantly.
> Documentation will be updated once the current refactoring is complete.

## Status

msgpack23 currently supports serialization and deserialization of a range of
C++ types, including standard containers and user-defined types.

The project is being refactored toward a modern C++20 API using
`std::expected` for error handling.

## Building

```bash
cmake -B build
cmake --build build
