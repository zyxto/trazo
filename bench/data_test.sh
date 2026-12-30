#!/bin/sh
# Values from outside, -v and -D: sh bench/data_test.sh   (after ./build.sh)
export LC_ALL=C; cd "$(dirname "$0")/.."; Z=$PWD/out/trazo; F=$PWD/fotos; T=$(mktemp -d); trap 'rm -r "$T"' EXIT; cd "$T"; bad=0
fail(){ bad=$((bad+1)); echo "FAIL $1"; }
is(){ [ "$2" = "$3" ] || { fail "$1"; printf 'got:\n%s\nwant:\n%s\n' "$2" "$3"; }; }
pic(){ cmp -s "$2" "$3" && [ -s "$2" ] || fail "$1"; } # the same picture
printf 'let nombre "Muestra"\nlet c gold\ncanvas 600x160 white\ntext $nombre 30\ntext "Hola {$nombre|w=800}" 20\ncol 90x20 $c\n' >a.tz
want(){ printf 'canvas 600x160 white\ntext "%s" 30\ntext "Hola {%s|w=800}" 20\ncol 90x20 %s\n' "$1" "$1" "$2" >w.tz; $Z -q w.tz w.png; }
want Muestra gold; $Z -q a.tz g.png; pic "a design alone shows its sample" g.png w.png
want "Ana Paz" red; $Z -q -v nombre="Ana Paz" -v C=red a.tz g.png; pic "-v" g.png w.png
want 'a\{x|w=600\}\{|\} $c ½' gold; $Z -q -v nombre='a{x|w=600}{|} $c ½' a.tz g.png; pic "a value is not code" g.png w.png
want 'uno\ndos' gold; $Z -q -v nombre="$(printf 'uno\ndos')" a.tz g.png; pic "a value of two lines" g.png w.png
is "a quote and a backslash" "$($Z -v nombre='5" \n' -b a.tz g.png)" 'ok 600x160 3 nodes 0 warnings
L4 text 0,0 600x38
L5 text 0,38 600x25
L6 col 0,63 90x20'
is "a value that nobody uses" "$($Z -v nombr=x a.tz g.png)" 'warn L1 value not used "nombr", did you mean nombre?
ok 600x160 3 nodes 1 warnings'
printf 'canvas 600x90 white\ntext "$ 5 $nombre $otro" 20\n' >b.tz
is "a name without a value" "$($Z -v nombre='$z' b.tz g.png)" 'warn L2 no value for "$otro"
ok 600x90 1 nodes 1 warnings'
is "without values nothing changes" "$($Z b.tz g.png)" 'ok 600x90 1 nodes 0 warnings'
is "-v without =" "$($Z -v nombre a.tz 2>&1)" '-v needs NAME=value, not nombre'
# tables
printf '\357\273\277 Nombre ;C;"Precio final"\r\n"Ana ""la"" Paz";teal;\r\n\r\nLuis ; red ;"1;2"\r\n' >t.csv
is "a table" "$($Z -D t.csv a.tz 'x/$precio_final/$NOMBRE.png')" 'not used in the design: $Precio_final
2 of 2 pictures written, 0 with warnings'
is "names of the files" "$(find x -type f | sort)" 'x/1;2/Luis.png
x/_/Ana "la" Paz.png'
$Z -q -v nombre='Ana "la" Paz' -v c=teal a.tz w.png; pic "row 1" 'x/_/Ana "la" Paz.png' w.png; want Luis red; pic "row 2" 'x/1;2/Luis.png' w.png
$Z -q -D - -d y -j 3 a.tz <t.csv; pic "numbered, from stdin, several at once" y/a-2.png w.png
$Z -q -v nombre=Luis -D t.csv -d y2 a.tz; pic "-v goes over the table" y2/a-2.png w.png
printf 'nombre\n../../out\n..\n/etc/x\n""\n' >e.csv; $Z -q -D e.csv a.tz 'in/$nombre/$nombre.png'
is "a value cannot leave its folder" "$(find . -name '-*.png' -o -name _.png | sort)" './in/-.-..-out/-.-..-out.png
./in/-./-..png
./in/-etc-x/-etc-x.png
./in/_/_.png'
rm -r in; err(){ printf "$2" >f.csv; is "$1" "$($Z -D f.csv a.tz "${4:-q/\$a.png}" 2>&1)" "$3"; [ ! -e q ] || fail "$1: it wrote something"; }
err "same file twice" 'a,b\n1,2\n3,4\n1,5\n' 'f.csv L2 and L4 would both be q/1.png: add another column to the name, or use -d'
err "more columns" 'a,b\n1,2\n\n1,2,3\n' 'f.csv L4: 3 columns, but the first row has 2. A text with commas goes in "quotes"'
err "fewer columns" 'a,b\n1\n' 'f.csv L2: 1 columns, but the first row has 2'
err "open quote" 'a,b\n1,2\n1,"2\n3\n' 'f.csv L3: a quote opens and never closes'
err "not UTF-8" 'a\n\361\n' 'f.csv: not a UTF-8 text: save it as "CSV UTF-8"'
err "twice the same name" 'a,A\n1,2\n' 'f.csv L1: two columns with the same name'
err "empty" '' 'f.csv: it is empty'
err "only names" 'a,b\n' 'f.csv: it has names but no rows'
err "a name without a column" 'a,b\n1,2\n' "the name of the pictures needs a column, in single quotes: 'folder/\$a.png'. There are: \$a \$b" q/.png
printf 'canvas 90x90 $c\n' >c.tz; printf 'c\nred\nrojito\n#fff\n' >c.csv; $Z -D c.csv c.tz >got && fail "a bad row must fail"
is "a bad row" "$(cut -c1-34 got)" 'c.csv L3
error L1 unknown word "rojito" (a 
2 of 3 rows are right, 0 with warn'
(echo c; yes rojito | head -90) >m.csv; is "many bad rows" "$($Z -j 4 -D m.csv c.tz | grep -c 'unknown word')" 20
# more photos than fit at once: 150, each in its row, and one in all of them
mkdir f; cp "$F/marca.png" f/; (echo n,foto; for i in $(seq 150); do printf 'canvas 8x8 rgb%d\n' $i >/dev/null; printf 'canvas 8x8 #%02x4080\n' $i >p.tz; $Z -q p.tz f/p$i.png; echo $i,p$i.png; done) >p.csv
printf 'canvas 40x40 white\nrow\n  img @marca.png 9x9\n  img @$foto 20x20\n' >p.tz; $Z -q -i f -D p.csv p.tz 'fo/$n.png' || fail "150 photos"
for i in 1 64 65 150; do $Z -q -i f -v foto=p$i.png p.tz w.png; pic "photo $i" fo/$i.png w.png; done
[ $bad = 0 ] && echo "data_test: all good" || { echo "data_test: $bad failed"; exit 1; }
