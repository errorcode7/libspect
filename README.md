# Libspect

**Libspect** (Library Inspector) is a powerful, lightweight tool for visualizing dynamic library loading processes on Linux. It uses the `ld.so` audit API (LD_AUDIT) to trace library dependencies in real-time without requiring debug symbols.

```
/bin/ls
├── [0.01ms] [LDCONFIG] libc.so.6
│   └── [0.01ms] [LDCONFIG] ld-linux-x86-64.so.2
├── [0.08ms] [LDCONFIG] libselinux.so.1
│   └── [0.15ms] [LDCONFIG] libpcre.so.3
...
```

## Features ✨

- **Tree View Visualization**: Display library loading hierarchy and dependencies
- **Startup Phase Detection**: Distinguish libraries loaded before `_start` vs after `main`
- **Search Method Detection**: Identify if a library was found via `RPATH`, `LD_LIBRARY_PATH`, `LDCONFIG`, or `DLOPEN`
- **Plugin Detection**: Automatically detects dynamically loaded plugins (Qt, GTK, etc.)
- **JSON Output**: Structural output for easier integration with other tools
- **Zero Dependencies**: Works out-of-the-box on modern Linux systems (glibc 2.2.5+)

## Installation 🛠️

```bash
git clone https://github.com/yourusername/libspect.git
cd libspect
make
```

## Usage 🚀

### 1. Tree View (Recommended)

Visualize the loading hierarchy:

```bash
./bin/libspect --tree /usr/bin/python3 -c "import sqlite3"
```

### 2. Timeline View

See flat loading timeline with timestamps:

```bash
./bin/libspect /bin/ls
```

### 3. JSON Output

For tool integration:

```bash
./bin/libspect --format=json /bin/ls
```

## Output Explained

- **[INIT]**: Loaded during interpreter initialization (before program start)
- **[START]**: Loaded during program startup (before main)
- **[MAIN]**: Loaded during execution (after main)
- **[DLOPEN]**: Loaded explicitly via `dlopen()` (plugins)

## License

MIT License
