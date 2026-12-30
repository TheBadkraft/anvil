# Sourced by check-conformance.sh and check-dump-valgrind.sh: the anvil-dump options a corpus input is run with, in one place so
# the two scripts cannot drift apart (check-dump-valgrind once missed --identity). conformance_opts <input> takes the path
# relative to conformance/cases and prints the options (nothing for a plain document).
#   failed-document/*              --failed-document, and --max-expanded N for "<name>.limit-<N>.<ext>" (FORMAT.md, "A failed document")
#   expansion-budget/*.limit-<N>.* --max-expanded N
#   refuse-includes/*              --refuse-includes (FORMAT.md, "Refusing includes")
#   include-reader/*               --include-folder include-reader/lib, but not the files in that folder
#   include-default/memory_*       --from-memory (FORMAT.md, "Text from memory"); allow_* also --allow-includes; the rest load by path
#   value-identity/*               --identity (with --fragment for a ".frag")
#   positions/*                    --positions (with --fragment for a ".frag"): FORMAT.md, "The positions mode"
#   *.frag --fragment, *.wscript --writer-script, *.bscript --builder-script, *.sscript --schema-script
conformance_opts() {
   case $1 in
      failed-document/*.limit-[0-9]*) set -- "$1" "${1#*.limit-}"; printf '%s\n' "--failed-document --max-expanded ${2%%.*}";;
      failed-document/*) printf '%s\n' --failed-document;;
      positions/*.frag) printf '%s\n' "--positions --fragment";;
      positions/*) printf '%s\n' --positions;;
      expansion-budget/*.limit-[0-9]*) set -- "$1" "${1#*.limit-}"; printf '%s\n' "--max-expanded ${2%%.*}";;
      refuse-includes/*) printf '%s\n' --refuse-includes;;
      include-reader/lib/*) ;;
      include-reader/*) printf '%s\n' "--include-folder include-reader/lib";;
      include-default/memory_*) printf '%s\n' --from-memory;;
      include-default/allow_*) printf '%s\n' "--from-memory --allow-includes";;
      value-identity/*.frag) printf '%s\n' "--identity --fragment";;
      value-identity/*) printf '%s\n' --identity;;
      *.frag) printf '%s\n' --fragment;;
      *.wscript) printf '%s\n' --writer-script;;
      *.bscript) printf '%s\n' --builder-script;;
      *.sscript) printf '%s\n' --schema-script;;
   esac
}
