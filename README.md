# smpeq

`smpeq` is a CLI utility (written in C++) for querying SMP/E information using the IBM-provided `GIMAPI` service routine. It allows you to look up zones, PTFs, HOLDDATA, etc. from your shell without having to open an ISPF panel or submitting batch jobs.

---

![Demo](https://private-user-images.githubusercontent.com/18665417/737549094-cceb4c15-00de-4597-a5e0-8d32d110b52f.mp4?jwt=eyJ0eXAiOiJKV1QiLCJhbGciOiJIUzI1NiJ9.eyJpc3MiOiJnaXRodWIuY29tIiwiYXVkIjoicmF3LmdpdGh1YnVzZXJjb250ZW50LmNvbSIsImtleSI6ImtleTUiLCJleHAiOjE3OTY5MzEwNTQsIm5iZiI6MTc5NjkzMDc1NCwicGF0aCI6Ii8xODY2NTQxNy83Mzc1NDkwOTQtY2NlYjRjMTUtMDBkZS00NTk3LWE1ZTAtOGQzMmQxMTBiNTJmLm1wND9YLUFtei1BbGdvcml0aG09QVdTNC1ITUFDLVNIQTI1NiZYLUFtei1DcmVkZW50aWFsPUFLSUFWQ09EWUxTQTUzUFFLNFpBJTJGMjAyNjEyMTAlMkZ1cy1lYXN0LTElMkZzMyUyRmF3czRfcmVxdWVzdCZYLUFtei1EYXRlPTIwMjYxMjEwVDE5MjU1NFomWC1BbXotRXhwaXJlcz0zMDAmWC1BbXotU2lnbmF0dXJlPTgyZWI5OWNhOTczNzg2OTcxOGJmZmY0ZTlkM2ViNTU5NzkyMTBmOTVjZGYwM2YzOTRmYWZlMjBlY2IyNzAyYjYmWC1BbXotU2lnbmVkSGVhZGVycz1ob3N0JnJlc3BvbnNlLWNvbnRlbnQtdHlwZT12aWRlbyUyRm1wNCJ9.gNbHAihHon6F7upGjyn1T5oIcuWRJXcGuSBkx4EQtVc)

---

## Install

1. Download a release: https://github.com/AC-Salas/smpeq/releases
2. Upload the `.pax` archive to your target system using binary transfer.
3. Extract the archive:
   ```sh
   pax -rvf smpeq-vX.X.X-zos.pax
   ```
4. *(Optional)* Copy `smpeq` into your `PATH` (e.g. `/usr/local/bin`) and copy `docs/` to `/usr/local/share/smpeq` (or point `SMPEQ_DOC_DIR` to the `docs/` directory). If building from source, `make install` handles this automatically.

---

## Building

Prerequisites:
- `xlC` and `make` available in your z/OS UNIX `PATH`
- Access to the GIMAPI C header at `SYS1.MACLIB(GIMHC370)` (provided with z/OS) during compilation
- **Runtime:** `SYS1.MIGLIB` in your `STEPLIB`, `LNKLST`, or `LPALST` so `GIMAPI` can be dynamically fetched at execution time

Clone and build:
```sh
git clone https://github.com/AC-Salas/smpeq.git
cd smpeq
make
```

To install `smpeq` to `/usr/local/bin` and documentation (`help.txt`, `filters.txt`, `completion.zsh`) to `/usr/local/share/smpeq`:
```sh
make install
```

---

## Specifying a CSI

If you usually query the same CSI, you can set `SMPEQ_CSI` in your shell config (`.zshrc`, `.profile`, etc.):

```sh
export SMPEQ_CSI=SMPE.GLOBAL.CSI
```

Alternatively, you can pass the CSI data set name on any command using `-c` (or `--csi`) to override the current setting:

```sh
smpeq -c SMPE.GLOBAL.CSI ...
```

---

## Examples

### Show help
```sh
smpeq -h
```

### List all zones in the CSI
```sh
smpeq -z
```

### List all entry types in a zone (and entry count for each)
```sh
smpeq -z MVST100 -t
```
*(Omitting `-t` with `-z MVST100` produces the same entry-type listing.)*

### Find which entry types contain a given entry name
```sh
smpeq -z MVST100 -t -e IEFBR14
```

### Search all entry types in a zone for an entry name
```sh
smpeq -z MVST100 -e IEFBR14
```

### Check the status of PTFs across multiple zones (CSV output)
```sh
smpeq -z MVST100,MVST200 -t SYSMOD -e UJ00001,UJ00002 --csv
```

### Display the hold actions and comments for a PTF in the GLOBAL zone (JSON output)
```sh
smpeq -z GLOBAL -t HOLDDATA -e UJ00002 --json
```

### List all PTFs and USERMODs in a zone
```sh
smpeq -z MVST100 -t :ptf,:usermod
```

### List all PTFs installed in a zone between Julian dates 25101 and 25331
```sh
smpeq -z MVST100 -t :ptf -f "date>=25101,date<=25331"
```

### Show help for GIMAPI filters (`-f "..."`)
```sh
smpeq --help-filters
```

### List all PTFs in a target zone associated with a SOURCEID
```sh
smpeq -z MVST100 -t :ptf -s PUT2501
```

### Find all PTFs for a specific FMID across every target zone
```sh
smpeq -z :target -t :ptf -f "fmid=HXYZ100"
```

### List all DDDEFs pointing to a specific DASD volume
```sh
smpeq -z MVST100 -t DDDEF -f "volume=VOL001"
```

---

## Options

| Flag | Long Flag | Description |
| :--- | :--- | :--- |
| `-c <dsn>` | `--csi <dsn>` | CSI data set name (optional if `SMPEQ_CSI` is set). |
| `-z [list]` | `--zone [list]` | Zone(s) to query (comma-separated): omit flag to query all zones; omit argument (`-z`) to list cataloged zones; pass name(s) (`-z MVST100,MVST200`) or selector(s) (`:target`, `:dlib`, `:global`). Passing `-z <name>` with no other query flags lists entry types in that zone. |
| `-t [list]` | `--type [list]` | Entry type(s) to query (comma-separated): omit flag to search all entry types (or `SYSMOD` when `-s` is used); omit argument (`-t`) to list matching entry types in the scoped zone(s); pass SMP/E type(s) (`SYSMOD`, `MOD`, `LMOD`, `DDDEF`) or SYSMOD subtype(s) (`:ptf`, `:usermod`, `:apar`, `:function`). |
| `-e <list>` | `--entry <list>` | Entry name(s) (comma-separated): omit flag to query all entries; pass a single name (`-e IEFBR14`) for a full detail card (when one match is found) or summary table (when multiple matches are found). |
| `-s [list]` | `--sourceid [list]` | SOURCEID query (comma-separated): omit argument (`-s`) to list all SOURCEIDs in the scoped zone(s); pass ID(s) (`-s RSU2501,PUT2501`) to list matching SYSMODs. |
| `-f <expr>` | `--filter <expr>` | Filter expression using `key=val` or native GIMAPI syntax (e.g. `-f type=ptf`, `-f "date>=25001,date<=25090"`). |
| | `--csv` | Output as CSV. |
| | `--json` | Output as JSON. |
| | `--completion` | Print the Zsh tab completion script (use with `eval`). |
| `-h` | `--help` | Show help and usage examples. |
| | `--help-filters` | Show filter syntax and alias reference. |
| `-v` | `--version` | Show `smpeq` and SMP/E `GIMAPI` version info. |

All zone, type, entry, and SOURCEID arguments are automatically uppercased. Broad queries without `-e <list>` and multi-match `-e <list>` queries display a uniform `ZONE | TYPE | ENTRY | FMID` summary table; single-match `-e <name>` queries display a full detail card.

---

## Tab Completion (currently Zsh-only)

`smpeq` includes context-aware tab completion for Zsh (supporting both `compdef` and a built-in `compctl` fallback for minimal z/OS Zsh installations). To enable it in your current shell session, run:

```sh
# If `smpeq` is NOT in your `PATH`
eval "$(./smpeq --completion)"

# If `smpeq` is installed in your `PATH`
eval "$(smpeq --completion)"
```

You can add the line above to your shell config (`.zshrc`) so it loads automatically.

Once loaded, pressing `<TAB>` after a flag will query your CSI based on what you have already typed:

- `-z <TAB>`: completes cataloged zone names plus `:target`, `:dlib`, and `:global`
- `-t <TAB>`: completes entry types in the selected `-z` zone (plus `:ptf`, `:usermod`, `:apar`, `:function`)
- `-e <TAB>`: completes entry names for the selected `-z` zone and `-t` type
- `-s <TAB>`: completes `SOURCEID`s in the selected `-z` zone (or `GLOBAL`)

---

## Quoting National Characters (`$`, `@`, `#`)

If an entry name contains `$`, wrap it in single quotes so your shell doesn't try to expand it as a variable:

```sh
smpeq -z GLOBAL -t SYSMOD -e 'a$bc001'
```
