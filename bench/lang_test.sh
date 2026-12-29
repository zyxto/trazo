#!/bin/sh
# Styled text, colour names, emoji and error reports: sh bench/lang_test.sh   (after ./build.sh)
cd "$(dirname "$0")/.."; T=$(mktemp -d); trap 'rm -r "$T"' EXIT; bad=0
rep(){ printf '%b' "$2" >$T/a.tz; out/trazo $4 $T/a.tz $T/a.png >$T/got; printf '%b' "$3" >$T/want; cmp -s $T/got $T/want || { bad=$((bad+1)); echo "FAIL $1"; diff $T/want $T/got; }; }
same(){ rm -f $T/a.png $T/b.png; printf 'canvas 600x200 white pad=20\n%s\n' "$2" >$T/a.tz; printf 'canvas 600x200 white pad=20\n%s\n' "$3" >$T/b.tz; out/trazo -q $4 $T/a.tz $T/a.png; out/trazo -q $4 $T/b.tz $T/b.png; cmp -s $T/a.png $T/b.png && [ -s $T/a.png ] || { bad=$((bad+1)); echo "FAIL $1: not the same picture"; }; }
E=fonts/extra/emoji.ttf; C=fonts/extra/cairo.ttf # not in the repository: those tests are skipped without them
rep "all errors at once" 'canvas 90x90 white\nrow gpa=1 align=middle\n  text "a" colr=red\nbox crimsn\ntxt "b" 200px\npath "M0 X" 9\n' 'error L2 unknown key "gpa", did you mean gap?
error L2 bad value "align=middle" (align=start, center, end or stretch)
error L3 unknown key "colr", did you mean a bare colour, like #ff5a1f?
error L4 unknown word "crimsn", did you mean crimson?
error L5 unknown element "txt", did you mean text?
error L5 bad size "200px" (like 200x90, *x_ or 50%x40)
error L6 bad path data
'
rep "each says it once" 'canvas 90x90\neach "1" "2" "3"\n  col foo=9\n' 'error L3 unknown key "foo" (pad gap r cols rows span cell self corner fit pos vb align justify fill stroke shadow at font rot scale skew matrix origin w sides bg from to lines dash cap join side taper tip tail smooth blur sat op lh ls zoom inner minw maxw minh maxh)\n'
rep "names" 'canvas 90x90\nlet brand #f00\ncol $brnd\n' 'error L3 no such name "$brnd", did you mean $brand?\n'
rep "inside braces" 'text "{a|pad=3} {b|bolt}" 20' 'error L1 only for a whole element: "pad=3" (inside {} use a size, a colour, w= ls= font= bg= mono serif underline strike; a plain brace is \\{)\nerror L1 unknown word "bolt", did you mean w=800?\n'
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
same "a quoted name inside a text" 'let n "Pedrito"
text "Hola {$n|w=800 teal}, $n" 30' 'text "Hola {Pedrito|w=800 teal}, Pedrito" 30'
same "a quoted name as the whole text" 'let n "Pedro Paz"
text $n 30' 'text "Pedro Paz" 30'
same "the last let wins" 'let n uno
let n dos
text "$n" 30' 'text "dos" 30'
same "component" 'def ficha
  col 90x_ $3 r=8 pad=6
    text "$1" 20
    text "$2" 14
row gap=10
  ficha "{a|w=800}|b" gold
  ficha "c" "d" teal' 'row gap=10
  col 90x_ gold r=8 pad=6
    text "{a|w=800}" 20
    text "b" 14
  col 90x_ teal r=8 pad=6
    text "c" 20
    text "d" 14'
same "component used before it is defined, inside each and another one" 'row gap=6
  each "a|gold" "b|teal"
    par "$1" $2
def par
  punto $2
  text "$1" 20
def punto
  circle 20 $1' 'row gap=6
  circle 20 gold
  text "a" 20
  circle 20 teal
  text "b" 20'
rep "component errors" 'def\n  col\ndef text\n  col\ndef uno\ndef dos nombre\n  col\ndef tres\n  col 9x9\ndef tres\n  col\ntres\n  col\ntrs\n' 'error L1 def needs a name: def NAME
error L3 already an element "text"
error L5 def needs its elements below, indented "uno"
error L6 def takes only a name; its data are $1, $2... "nombre"
error L10 defined twice "tres"
error L12 a component cannot have children "tres"
error L14 unknown element "trs", did you mean tres?
'
rep "component inside itself" 'def a\n  col\n    a\na\n' 'error L2 nested too deep\n'
rep "text only" 'canvas 90x90\nrow underline lines=2 bg=red\ntext "a" 20 background=red\n' 'error L2 only for text: "underline" (write it in a text)
error L2 only for text: "lines=2" (write it in a text)
error L2 unknown key "bg", did you mean a bare colour, like #ff5a1f?
error L3 unknown key "background", did you mean bg=#ffe14a?
'
same "background and lines of a part" 'text "{Hola mundo|bg=gold underline strike}" 40' 'text "Hola mundo" 40 bg=gold underline strike'
rep "contrast over the background of a part" 'canvas 400x90 white\ntext "a {bcd|bg=black white} {e|white}" 20 black\n' 'warn L2 contrast 1<4.5 "e"\nok 400x90 1 nodes 1 warnings\n'
rep "lines" 'canvas 400x300 white\ntext "uno dos tres cuatro" 20 100x_ lines=1\ntext "uno dos tres cuatro" 20 100x_ lines=2\ntext "uno dos" 20 100x_ lines=2\ntext "supercalifragilistico" 20 100x_ lines=3\ntext "a\\\\nb\\\\nc" 20 lines=2\n' 'ok 400x300 5 nodes 0 warnings
L2 text 0,0 100x25 cut
L3 text 0,25 100x50 2ln cut
L4 text 0,75 100x25
L5 text 0,100 100x25 cut
L6 text 0,125 400x50 2ln cut
' -b
same "lines with room to spare" 'text "Hola mundo" 40 lines=2' 'text "Hola mundo" 40'
rep "limits" 'canvas 800x600 white gap=10 align=start\nrow minw=200 maxw=400\n  text "corto" 30\nrow minw=200 maxw=400\n  text "un texto mucho mas largo que cuatrocientos" 30 fit=1\nrow 760x40 gap=10\n  col *x* maxw=100\n  col *x*\n  col *x* minw=400\ncol 100x200\n  col *x* maxh=30\n  col *x*\ncol 90x90 maxw=50 minw=70 minh=95\n' 'ok 800x600 12 nodes 0 warnings
L2 row 0,0 200x38
L3 text 0,0 75x38
L4 row 0,48 400x23
L5 text 0,48 400x23
L6 row 0,80 760x40
L7 col 0,80 100x40
L8 col 110,80 240x40
L9 col 360,80 400x40
L10 col 0,130 100x200
L11 col 0,130 100x30
L12 col 0,160 100x170
L13 col 0,340 70x95
' -b
rep "limits by other names" 'canvas 90x90\ncol min-width=30 maxHeight=9 hug\n' 'error L2 unknown key "min-width", did you mean minw=200?
error L2 unknown key "maxHeight", did you mean maxh=300?
error L2 unknown word "hug", did you mean _x_?
'
same "an arc in parts of a hundred" 'arc 150 from=10% to=75% gold inner=.5' 'arc 150 from=36 to=270 gold inner=.5'
same "an arc over the top" 'arc 150 from=300 to=60 stroke=9,teal' 'arc 150 from=-60 to=60 stroke=9,teal'
same "shadows: the first one on top" 'col 90x90 at=30,30 shadow=9,0,red shadow=20,8,blue white' 'col 90x90 at=30,30 shadow=20,8,blue
col 90x90 at=30,30 shadow=9,0,red white'
same "inner shadow with no blur or offset" 'col 90x90 white shadow=inset,0,0,#0000' 'col 90x90 white'
same "options that say what is already so" 'col 90x90 stroke=6,teal' 'col 90x90 stroke=6,teal side=in join=miter'
same "dots by hand" 'path "M9 9H200" 220x20 vb=220,20 stroke=6,teal dash=dots' 'path "M9 9H200" 220x20 vb=220,20 stroke=6,teal dash=0,12 cap=round'
same "dashes that stop fitting are a whole line" 'path "M10 10H60" 90x20 vb=90,20 stroke=4,teal cap=butt' 'path "M10 10H60" 90x20 vb=90,20 stroke=4,teal dash=900,1'
same "one dash stands for its gap too" 'col 90x90 stroke=3,teal dash=9' 'col 90x90 stroke=3,teal dash=9,9'
rep "stroke options" 'canvas 300x200\ncol 9x9 dash=4\ncol 9x9 stroke=1,red dash=0 side=left tip=arrow\npath "M0 0L9 9" 9 stroke=1,red dashed arrow stroke-linecap=round\n' 'error L2 dash= cap= join= side= taper= tip= tail= need a line: add stroke=2,#hex
error L3 bad value "dash=0" (dash=12,8 or dash=dots)
error L3 bad value "side=left" (side=in, center or out)
error L3 only for lines: "tip=arrow" (write it in a path or an arc)
error L4 unknown word "dashed", did you mean dash=12,8?
error L4 unknown word "arrow", did you mean tip=arrow?
error L4 unknown key "stroke-linecap", did you mean cap=round?
'
rep "contrast of a letter is against its line" 'canvas 400x120 white\ntext "Hola" 60 white stroke=5,navy\ntext "x" 20 none stroke=1,navy\n' 'ok 400x120 2 nodes 0 warnings\n'
if [ -f $E ]; then rep "emoji" 'canvas 400x90 white\ntext "🚀 👩‍💻 ❤️ 1️⃣ ✓" 30 black\n' 'ok 400x90 1 nodes 0 warnings\n' "-f emoji=$E"; else echo "skipped emoji: no $E"; fi
if [ -f $E ] && [ -f $C ]; then printf 'canvas 300x90 white\ntext "رقم 2027" 40 font=cairo\n' >$T/a.tz; out/trazo -q -f $C $T/a.tz $T/1.png; out/trazo -q -f $E -f $C $T/a.tz $T/2.png; out/trazo -q -f fonts/extra $T/a.tz $T/3.png
  cmp -s $T/1.png $T/2.png && cmp -s $T/1.png $T/3.png || { bad=$((bad+1)); echo "FAIL an emoji font or a folder changes other text"; }; fi
printf 'text "x" 20 font=nope' >$T/a.tz; out/trazo -f src $T/a.tz >$T/got; grep -q 'font not loaded "nope"' $T/got || { bad=$((bad+1)); echo "FAIL unknown font"; }
for d in og anillos oferta relieve inmobiliaria trazos; do for i in sse2 avx2; do out/trazo --isa $i -q -i fotos ejemplos/$d.tz $T/$i.png; done; cmp -s $T/sse2.png $T/avx2.png || { bad=$((bad+1)); echo "FAIL sse2 and avx2 differ in $d"; }; done
[ $bad = 0 ] && echo "lang_test: all good" || { echo "lang_test: $bad failed"; exit 1; }
