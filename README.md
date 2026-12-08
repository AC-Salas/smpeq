# smpeq

`smpeq` is a CLI utility (written in C++) for querying SMP/E information using the IBM-provided `GIMAPI` service routine. It allows you to look up zones, PTFs, HOLDDATA, etc. from your shell without having to open an ISPF panel or submitting batch jobs.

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
export SMPEQ_CSI=GIME.VSM.GLOBAL.CSI
```

Alternatively, you can pass the CSI data set name on any command using `-c` (or `--csi`) to override the current setting:

```sh
smpeq -c GIME.VSM.GLOBAL.CSI ...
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
smpeq -z ZOSTA32 -t
```
*(Omitting `-t` with `-z ZOSTA32` produces the same entry-type listing.)*

### Check the status of a PTF across all zones (CSV output)
```sh
smpeq -t SYSMOD -e UO06684 --csv
```

### Display the hold actions and comments for a PTF in the GLOBAL zone (JSON output)
```sh
smpeq -z GLOBAL -t HOLDDATA -e UO10216 --json
```

### List all USERMODs in a zone
```sh
smpeq -z ZOSTA32 -t :usermod
```

### List all PTFs installed in a zone between Julian dates 26101 and 26331 (2026-04-11 to 2026-11-27)
```sh
smpeq -z ZOSTA32 -t :ptf -f "date>=26101,date<=26331"
```

### Show help for GIMAPI filters (`-f "..."`)
```sh
smpeq --help-filters
```

### List all PTFs in a target zone associated with a SOURCEID
```sh
smpeq -z ZOSTA32 -t :ptf -s PUT2611
```

### Find all PTFs for a specific FMID across every target zone
```sh
smpeq -z :target -t :ptf -f "fmid=HOS3310"
```

### List all DDDEFs pointing to a specific DASD volume
```sh
smpeq -z ZOSTA32 -t DDDEF -f "volume=SMPR32"
```

---

## Options

| Flag | Long Flag | Description |
| :--- | :--- | :--- |
| `-c <dsn>` | `--csi <dsn>` | CSI data set name (optional if `SMPEQ_CSI` is set). |
| `-z [name]` | `--zone [name]` | Zone to query: omit flag to query all zones; omit argument (`-z`) to list cataloged zones; pass a name (`-z MVST100`) or group (`-z :target`, `-z :dlib`, `-z :global`). Passing `-z <name>` with no other query flags lists entry types in that zone. |
| `-t [type]` | `--type [type]` | Entry type to query: omit argument (`-t`) to list entry types in the scoped zone(s); pass an SMP/E type (`-t SYSMOD`, `-t MOD`, `-t LMOD`, `-t DDDEF`) or SYSMOD subtype (`-t :ptf`, `-t :usermod`, `-t :apar`, `-t :function`). |
| `-e [name]` | `--entry [name]` | Entry name: omit argument to list all entries of the selected type; pass a name (`-e IEFBR14`) for a full detail card (single zone) or summary table (multiple zones). |
| `-s [id]` | `--sourceid [id]` | SOURCEID query: omit argument (`-s`) to list all SOURCEIDs in the scoped zone(s); pass an ID (`-s RSU2609`) to list matching SYSMODs. |
| `-f <expr>` | `--filter <expr>` | Filter expression using `key=val` or native GIMAPI syntax (e.g. `-f type=ptf`, `-f "date>=26001,date<=26090"`). |
| | `--csv` | Output as CSV. |
| | `--json` | Output as JSON. |
| | `--completion` | Print the Zsh tab completion script (use with `eval`). |
| `-h` | `--help` | Show help and usage examples. |
| | `--help-filters` | Show filter syntax and alias reference. |
| `-v` | `--version` | Show `smpeq` and SMP/E `GIMAPI` version info. |

All zone, type, and entry names are automatically uppercased. Broad queries without `-e <name>` and multi-zone `-e <name>` queries display a uniform `ZONE | TYPE | ENTRY | FMID` summary table; single-zone `-e <name>` queries display a full detail card.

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
