# smpeq

`smpeq` is a CLI for querying SMP/E information using the IBM-provided `GIMAPI` service routine. Look up zones, PTFs, SYSMODs, and elements directly from your shell without opening ISPF panels or submitting batch jobs.

---

## Install

1. Download a release from [GitHub Releases](https://github.com/AC-Salas/smpeq/releases).
2. Extract the zip file
3. Upload the `.pax` archive to your target system using binary transfer.
4. Extract the archive: `pax -rvf smpeq-vX.X.X-zos.pax`
5. *(Optional)* Install system-wide: `make install`

## Building

Prerequisites:
- **Build:** `xlc` and `make` in your z/OS UNIX `PATH`, plus access to `SYS1.MACLIB(GIMHC370)`
- **Runtime:** `SYS1.MIGLIB` in your `STEPLIB`, `LNKLST`, or `LPALST` so `GIMAPI` can be dynamically fetched

Clone and build:
```sh
git clone https://github.com/AC-Salas/smpeq.git
cd smpeq
make
```

---

## Specifying a CSI

If you usually query the same CSI, set `SMPEQ_CSI` in your shell config (`.zshrc`, `.profile`, etc.):

```sh
export SMPEQ_CSI=GIME.VSM.GLOBAL.CSI
```

You can also pass `-c` (or `--csi`) on any command to override `$SMPEQ_CSI`:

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

### List all entry types in a zone (and the entry count for each)
```sh
smpeq -z ZOSTA32 -t
```

### Check a PTF's status (received, applied, or accepted) across all zones in CSV format
```sh
smpeq -t SYSMOD -e UO06684 --csv
```

### Display hold actions and comments for a PTF in the GLOBAL zone in JSON format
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
| `-c <dsn>` | `--csi <dsn>` | CSI dataset name (overrides `SMPEQ_CSI`). |
| `-z [name]` | `--zone [name]` | Zone to query: omit flag to query all zones; omit argument (`-z`) to list cataloged zones; pass a name (`-z MVST100`) or group (`-z :target`, `-z :dlib`, `-z :global`). |
| `-t [type]` | `--type [type]` | Entry type to query: omit argument (`-t`) to list entry types in the scoped zone(s); pass an SMP/E type (`-t SYSMOD`, `-t MOD`, `-t LMOD`, `-t DDDEF`) or SYSMOD subtype (`-t :ptf`, `-t :usermod`, `-t :apar`, `-t :function`). |
| `-e [name]` | `--entry [name]` | Entry name: omit argument to list all entries of the selected type; pass a name (`-e IEFBR14`) for a detail card (single zone) or summary table (multiple zones). |
| `-s [id]` | `--sourceid [id]` | SOURCEID query: omit argument (`-s`) to list all SOURCEIDs in the scoped zone(s); pass an ID (`-s RSU2609`) to list matching SYSMODs. |
| `-f <expr>` | `--filter <expr>` | Filter expression using `key=val` or native GIMAPI syntax (e.g., `-f type=ptf`, `-f "date>=26001,date<=26090"`). |
| | `--csv` | Output as CSV. |
| | `--json` | Output as JSON. |
| | `--completion` | Print the Zsh tab completion script (use with `eval`). |
| `-h` | `--help` | Show help and usage examples. |
| | `--help-filters` | Show filter shorthands and all valid GIMAPI subentries. |
| `-v` | `--version` | Show `smpeq` and SMP/E `GIMAPI` version info. |

All zone, type, entry, and `SOURCEID` arguments are automatically uppercased.

---

## Tab Completion (Zsh-only)

`smpeq` includes context-aware tab completion for Zsh. To enable it in your current shell session, run:

```sh
# If `smpeq` is NOT in your `PATH`
eval "$(./smpeq --completion)"

# If `smpeq` is installed in your `PATH`
eval "$(smpeq --completion)"
```

Add the appropriate line above to your `.zshrc` to load completion automatically.

Once loaded, pressing `<TAB>` after a flag queries your CSI based on what you have already typed:

- `-z <TAB>`: completes cataloged zone names plus `:target`, `:dlib`, and `:global`
- `-t <TAB>`: completes entry types in the selected `-z` zone (plus `:ptf`, `:usermod`, `:apar`, `:function`)
- `-e <TAB>`: completes entry names for the selected `-z` zone and `-t` type
- `-s <TAB>`: completes `SOURCEID`s in the selected `-z` zone (or `GLOBAL`)

---

## Quoting National Characters (`$`, `@`, `#`)

If an entry name contains `$`, wrap it in single quotes so your shell does not expand it as a variable:

```sh
smpeq -z GLOBAL -t SYSMOD -e 'a$bc001'
```
