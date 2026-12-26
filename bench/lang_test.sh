#!/bin/sh
# Styled text, colour names, emoji and error reports: sh bench/lang_test.sh   (after ./build.sh)
cd "$(dirname "$0")/.."; T=$(mktemp -d); trap 'rm -r "$T"' EXIT; bad=0
rep(){ printf '%b' "$2" >$T/a.tz; out/trazo $4 $T/a.tz $T/a.png >$T/got; printf '%b' "$3" >$T/want; cmp -s $T/got $T/want || { bad=$((bad+1)); echo "FAIL $1"; diff $T/want $T/got; }; }
same(){ printf 'canvas 600x200 white pad=20\n%s\n' "$2" >$T/a.tz; printf 'canvas 600x200 white pad=20\n%s\n' "$3" >$T/b.tz; out/trazo -q $4 $T/a.tz $T/a.png; out/trazo -q $4 $T/b.tz $T/b.png; cmp -s $T/a.png $T/b.png && [ -s $T/a.png ] || { bad=$((bad+1)); echo "FAIL $1: not the same picture"; }; }
E=fonts/extra/emoji.ttf; C=fonts/extra/cairo.ttf # not in the repository: those tests are skipped without them
rep "all errors at once" 'canvas 90x90 white\nrow gpa=1 align=middle\n  text "a" colr=red\nbox crimsn\ntxt "b" 200px\npath "M0 X" 9\n' 'error L2 unknown key "gpa", did you mean gap?
error L2 bad value "align=middle" (align=start, center, end or stretch)
error L3 unknown key "colr", did you mean a bare colour, like #ff5a1f?
error L4 unknown word "crimsn", did you mean crimson?
error L5 unknown element "txt", did you mean text?
error L5 bad size "200px" (like 200x90, *x_ or 50%x40)
error L6 bad path data
'
rep "each says it once" 'canvas 90x90\neach "1" "2" "3"\n  col foo=9\n' 'error L3 unknown key "foo" (pad gap r cols rows span cell self corner fit pos vb align justify fill stroke shadow at font rot scale skew matrix origin w sides smooth blur sat op lh ls zoom inner)\n'
rep "names" 'canvas 90x90\nlet brand #f00\ncol $brnd\n' 'error L3 no such name "$brnd", did you mean $brand?\n'
rep "inside braces" 'text "{a|pad=3} {b|bolt}" 20' 'error L1 only for a whole element: "pad=3" (inside {} use a size, a colour, w= ls= font= mono serif; a plain brace is \\{)\nerror L1 unknown word "bolt", did you mean w=800?\n'
rep "missing letters" 'canvas 400x90 white\ntext "a 字 b" 20 black\n' 'warn L2 missing-glyph 字 "a 字 b"\nok 400x90 1 nodes 1 warnings\n'
rep "contrast of a part" 'canvas 400x90 white\ntext "a {bcd|yellow}" 20 black\n' 'warn L2 contrast 1.1<4.5 "bcd"\nok 400x90 1 nodes 1 warnings\n'
same "whole text in one style" 'text "{Hola mundo|w=800 teal ls=2}" 40' 'text "Hola mundo" 40 #008080 w=800 ls=2'
same "a size inside" 'text "{Hola mundo|40}" 20' 'text "Hola mundo" 40'
same "nested" 'text "{a {b|w=800} c|red}" 40' 'text "{a |red}{b|red w=800}{ c|red}" 40'
same "plain braces" 'text "\{a|b} {c} {" 30' 'text "\{a|b\} \{c\} \{" 30'
same "bars in each" 'each "x {y|w=800}|z"
  text "$1 $2" 30' 'text "x {y|w=800} z" 30'
same "colour names" 'col 90x40 red>transparent@90' 'col 90x40 #ff0000>#00000000@90'
same "digits after a borrowed sign keep their font" 'text "✓ 12" 40 mono' 'text "{✓|font=sans} 12" 40 mono'
if [ -f $E ]; then rep "emoji" 'canvas 400x90 white\ntext "🚀 👩‍💻 ❤️ 1️⃣ ✓" 30 black\n' 'ok 400x90 1 nodes 0 warnings\n' "-f emoji=$E"; else echo "skipped emoji: no $E"; fi
if [ -f $E ] && [ -f $C ]; then printf 'canvas 300x90 white\ntext "رقم 2027" 40 font=cairo\n' >$T/a.tz; out/trazo -q -f $C $T/a.tz $T/1.png; out/trazo -q -f $E -f $C $T/a.tz $T/2.png; out/trazo -q -f fonts/extra $T/a.tz $T/3.png
  cmp -s $T/1.png $T/2.png && cmp -s $T/1.png $T/3.png || { bad=$((bad+1)); echo "FAIL an emoji font or a folder changes other text"; }; fi
printf 'text "x" 20 font=nope' >$T/a.tz; out/trazo -f src $T/a.tz >$T/got; grep -q 'font not loaded "nope"' $T/got || { bad=$((bad+1)); echo "FAIL unknown font"; }
for i in sse2 avx2; do out/trazo --isa $i -q ejemplos/og.tz $T/$i.png; done; cmp -s $T/sse2.png $T/avx2.png || { bad=$((bad+1)); echo "FAIL sse2 and avx2 differ"; }
[ $bad = 0 ] && echo "lang_test: all good" || { echo "lang_test: $bad failed"; exit 1; }
