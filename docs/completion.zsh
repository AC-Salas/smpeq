#compdef smpeq
# Zsh tab-completion script for smpeq.
# Load with: eval "$(smpeq --completion)"

if ! (( $+functions[compdef] )); then
    autoload -Uz compinit 2>/dev/null && compinit 2>/dev/null
fi

if (( $+functions[compdef] )); then
    _smpeq_complete() {
        local cmd="${words[1]}"
        local prev="${words[CURRENT-1]}"
        local csi_flag="" zone_val="" type_val=""
        local i=2

        # Scan prior arguments to capture -c, -z, and -t context for dynamic lookups
        while (( i < CURRENT )); do
            case "${words[i]}" in
                -c|--csi)  (( i++ )); csi_flag="-c ${words[i]}" ;;
                -z|--zone) (( i++ )); zone_val="${words[i]}" ;;
                -t|--type) (( i++ )); type_val="${words[i]}" ;;
            esac
            (( i++ ))
        done

        local -a items
        case "$prev" in
            -z|--zone)
                items=(${(f)"$("$cmd" ${=csi_flag} --_list-zones 2>/dev/null)"})
                items+=(GLOBAL :target :dlib :global)
                compadd -a items
                return ;;
            -t|--type)
                if [[ -n "$zone_val" && "$zone_val" != :* ]]; then
                    items=(${(f)"$("$cmd" ${=csi_flag} -z "$zone_val" -t --csv 2>/dev/null | awk -F, 'NR>1 {gsub(/"/,"", $2); if($2 != "") print $2}')"})
                else
                    items=(SYSMOD MOD LMOD MAC SRC DLIB DDDEF ELEMENT HOLDDATA)
                fi
                items+=(:ptf :usermod :apar :function)
                compadd -a items
                return ;;
            -e|--entry)
                if [[ -n "$type_val" ]]; then
                    local zflag=""
                    [[ -n "$zone_val" ]] && zflag="-z $zone_val"
                    items=(${(f)"$("$cmd" ${=csi_flag} ${=zflag} -t "$type_val" -e --csv 2>/dev/null | awk -F, 'NR>1 {gsub(/"/,"", $3); if($3 != "") print $3}')"})
                    compadd -a items
                fi
                return ;;
            -s|--sourceid)
                local sz="${zone_val:-GLOBAL}"
                [[ "$sz" == :* ]] && sz="GLOBAL"
                items=(${(f)"$("$cmd" ${=csi_flag} -z "$sz" -s --csv 2>/dev/null | awk -F, 'NR>1 {gsub(/"/,"", $2); if($2 != "") print $2}')"})
                compadd -a items
                return ;;
        esac

        local -a opts
        opts=(
            '-c[CSI dataset name]:csi:'
            '--csi[CSI dataset name]:csi:'
            '-z[Zone name or selector]:zone:'
            '--zone[Zone name or selector]:zone:'
            '-t[Entry type or selector]:type:'
            '--type[Entry type or selector]:type:'
            '-e[Entry name]:entry:'
            '--entry[Entry name]:entry:'
            '-s[SOURCEID]:sourceid:'
            '--sourceid[SOURCEID]:sourceid:'
            '-f[Filter expression]:filter:'
            '--filter[Filter expression]:filter:'
            '--csv[Output as CSV]'
            '--json[Output as JSON]'
            '--completion[Print Zsh completion script]'
            '-h[Show help]'
            '--help[Show help]'
            '--help-filters[Show filter help]'
            '-v[Show version]'
            '--version[Show version]'
        )
        _arguments -s $opts
    }

    compdef _smpeq_complete smpeq ./smpeq
else
    # Fallback for minimal Zsh builds (e.g. z/OS USS) without compinit/compsys
    _smpeq_compctl() {
        local -a words
        local cur
        read -cA words
        read -cn cur

        local cmd="${words[1]}"
        local prev="${words[cur-1]}"
        local csi_flag="" zone_val="" type_val=""
        local i=2

        while (( i < cur )); do
            case "${words[i]}" in
                -c|--csi)  (( i++ )); csi_flag="-c ${words[i]}" ;;
                -z|--zone) (( i++ )); zone_val="${words[i]}" ;;
                -t|--type) (( i++ )); type_val="${words[i]}" ;;
            esac
            (( i++ ))
        done

        case "$prev" in
            -z|--zone)
                reply=(${(f)"$("$cmd" ${=csi_flag} --_list-zones 2>/dev/null)"})
                reply+=(GLOBAL :target :dlib :global)
                return ;;
            -t|--type)
                if [[ -n "$zone_val" && "$zone_val" != :* ]]; then
                    reply=(${(f)"$("$cmd" ${=csi_flag} -z "$zone_val" -t --csv 2>/dev/null | awk -F, 'NR>1 {gsub(/"/,"", $2); if($2 != "") print $2}')"})
                else
                    reply=(SYSMOD MOD LMOD MAC SRC DLIB DDDEF ELEMENT HOLDDATA)
                fi
                reply+=(:ptf :usermod :apar :function)
                return ;;
            -e|--entry)
                if [[ -n "$type_val" ]]; then
                    local zflag=""
                    [[ -n "$zone_val" ]] && zflag="-z $zone_val"
                    reply=(${(f)"$("$cmd" ${=csi_flag} ${=zflag} -t "$type_val" -e --csv 2>/dev/null | awk -F, 'NR>1 {gsub(/"/,"", $3); if($3 != "") print $3}')"})
                else
                    reply=()
                fi
                return ;;
            -s|--sourceid)
                local sz="${zone_val:-GLOBAL}"
                [[ "$sz" == :* ]] && sz="GLOBAL"
                reply=(${(f)"$("$cmd" ${=csi_flag} -z "$sz" -s --csv 2>/dev/null | awk -F, 'NR>1 {gsub(/"/,"", $2); if($2 != "") print $2}')"})
                return ;;
        esac

        reply=(-c --csi -z --zone -t --type -e --entry -s --sourceid -f --filter --csv --json --completion -h --help --help-filters -v --version)
    }

    compctl -K _smpeq_compctl smpeq ./smpeq
fi
