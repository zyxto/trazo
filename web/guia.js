// The guide for people. Each part: title, explanation (`code` allowed), an optional design that the page draws, and an optional table.
const GUIDE=[
['Cómo se lee una línea',['Cada línea es un elemento: primero qué es y después cómo es, en cualquier orden. Lo que va adentro de otro elemento se escribe debajo, con sangría.','`canvas` es el lienzo y va antes que los demás elementos. Lo que le sigue se apila de arriba hacia abajo.'],
`canvas 640x220 white pad=28 gap=14
text "Hola" 44 w=800
row gap=12
  col 120x70 tomato r=10
  col 120x70 gold r=10`],
['Tamaños: qué es `*x*`',['Un tamaño se escribe `ANCHOxALTO`. Cada lado puede ser un número de píxeles o uno de estos signos. El asterisco ocupa el espacio que quede: `*x*` llena el ancho y el alto, y `*x90` llena el ancho y mide 90 de alto.','Si varios vecinos tienen asterisco, se reparten el espacio. Con `2*`, uno se lleva el doble.'],
`canvas 640x220 white pad=20
row *x* gap=10
  col 110x* #10201d r=8 center
    text "110x*" 20 mono white
  col *x* #2b4a9b r=8 center
    text "*x*" 20 mono white
  col 2*x* teal r=8 center
    text "2*x*" 20 mono white
  col *x90 tomato r=8 center
    text "*x90" 20 mono black`,
[['200x90','200 píxeles de ancho y 90 de alto'],['*','ocupa el espacio que quede'],['2*','lo mismo, con el doble de parte que un `*`'],['_','mide lo que mida su contenido; es lo normal si no escribes tamaño'],['50%','la mitad del elemento que lo contiene'],['minw=200 maxw=600','ancho mínimo y máximo; `minh` y `maxh` son para el alto'],['40','un solo número vale para los dos lados; en un `text`, es el tamaño de letra']]],
['Que se adapte a lo que lleva adentro',['Si vienes de Figma: `_` es «Hug», `*` es «Fill» y un número es «Fixed». Como `_` es lo normal, una tarjeta sin tamaño crece sola con su texto.','`minw` y `maxw` le ponen un mínimo y un máximo al ancho; `minh` y `maxh`, al alto. Si el texto puede pasarse del máximo, súmale `fit=1` para que achique la letra o `lines=1` para que se corte. Un adorno que deba seguir a la tarjeta va adentro, con `at=0,0` y tamaño `*x*`.'],
`def precio
  col minw=190 maxw=420 crimson r=10 pad=12,18
    text "$1" 28 w=800 white fit=1
canvas 640x270 white pad=20 gap=12 align=start
precio "USD 900"
precio "ARS 1.875.000.000"
precio "ARS 1.875.000.000 más expensas"`,
[['minw=190','aunque el contenido sea corto, no mide menos'],['maxw=420','aunque sea largo, no mide más'],['*x_ maxw=600','ocupa el lugar que haya, hasta 600'],['Los dos se cruzan','si el mínimo es mayor que el máximo, gana el mínimo']]],
['Ordenar: fila, columna y grilla',['`row` pone lo de adentro en fila, `col` en columna y `grid 3` en tres columnas parejas. `gap` es la separación entre elementos y `pad`, el margen interior.','`justify` acomoda en el sentido en que avanzan los elementos y `align`, en el otro. `center` a secas centra en los dos.'],
`canvas 640x260 white pad=20 gap=14
row *x60 #e3ebe8 r=8 pad=10 align=center justify=between
  text "Izquierda" 18
  text "Centro" 18
  text "Derecha" 18
grid 3 *x* gap=10
  each "1" "2" "3" "4" "5"
    col #1d4b44 r=8 center
      text "$1" 24 w=800 white`,
[['gap=8','separación entre elementos; `gap=8,20` da la vertical y la horizontal'],['pad=16','margen interior; `pad=10,20` es arriba y abajo, y a los lados'],['align=','`start`, `center`, `end` o `stretch`'],['justify=','`start`, `center`, `end` o `between`'],['self=end','cambia la alineación de un solo elemento'],['spacer','un hueco que empuja a sus vecinos'],['wrap','deja que una fila siga en otro renglón'],['grid cols=200,*','columnas a medida; `cols=220+` pone todas las que entren'],['span=2x1','en una grilla, ocupa dos columnas; `cell=2,1` elige la celda']]],
['Texto',['El texto va entre comillas y el número suelto es su tamaño. Cuidado con `w=`: es el grosor de la letra (400, 600 u 800), no el ancho.','Para cambiar solo una parte, enciérrala entre llaves y escribe su estilo después de la barra.'],
`canvas 640x230 white pad=24 gap=8
text "Título grande" 48 w=800 ls=-1
text "Antes {$ 480|gray} y ahora {$ 315|w=800 34 seagreen}" 24
text "Con {serif|serif 30}, {mono|mono} y {color|crimson}." 24`,
[['w=800','grosor: 400, 600 u 800'],['ls=-1','espacio entre letras'],['lh=1.2','alto de cada renglón'],['mono','letra de ancho fijo; `serif` es la otra que viene incluida'],['font=NOMBRE','otra fuente: elígela en «Fuentes y fotos», que las trae de Fontsource, o agrega tu archivo. Ahí mismo le cambias el nombre'],['center','centra los renglones; también `left` y `right`'],['fit=2','achica la letra hasta que entre en 2 renglones'],['lines=2','deja 2 renglones y corta el resto con «…»'],['bal','reparte los renglones para que queden parejos'],['\\n','salto de línea dentro del texto']]],
['Resaltar, subrayar y tachar',['`bg=` pinta un fondo detrás de las letras, `underline` las subraya y `strike` las tacha. Sirven para el texto entero o, entre llaves, para una parte.','`lines=` pone un límite de renglones: lo que no entra se corta con puntos suspensivos. Úsalo cuando el texto venga de datos y no sepas cuánto mide.'],
`canvas 640x240 white pad=24 gap=14
text "{OFERTA|bg=crimson white w=800} {$ 480|strike gray} {$ 315|w=800 34}" 24
text "Termina el {domingo|underline w=600} y es para {todo el local|bg=#ffe14a}." 24
row gap=20
  text "Un texto que no se sabe cuánto va a medir" 20 *x_ lines=1
  text "Otro texto que tampoco se sabe cuánto va a medir, pero con más lugar para mostrarse" 20 *x_ lines=2`,
[['bg=#ffe14a','fondo detrás de las letras; también acepta un degradado'],['underline','subrayado, del color del texto'],['strike','tachado, del color del texto'],['lines=1','un solo renglón, con «…» si no entra']]],
['Colores y degradados',['Un color escrito solo es el relleno. Vale `#ff5a1f`, con dos cifras más para la transparencia (`#ff5a1f80`), o un nombre de CSS como `teal`.','Con `>` entre colores se hace un degradado. Después de `@` va el ángulo, o una `r` para que salga desde el centro.'],
`canvas 640x170 white pad=20
row *x* gap=12
  col *x* tomato r=10
  col *x* #ff634780 r=10
  col *x* gold>tomato r=10
  col *x* teal>gold@90 r=10
  col *x* white>teal@r r=10`,
[['fill=','el relleno, cuando prefieres decirlo con nombre'],['op=.5','transparencia de todo el elemento'],['none','sin relleno']]],
['Bordes, esquinas y efectos',['`r` redondea las esquinas y `corner` cambia su forma. La sombra lleva tres datos: cuánto baja, cuánto se difumina y su color. Con `inset,` adelante cae hacia adentro, como si el elemento estuviera hundido. Puedes escribir varias: la primera queda arriba.','`blur` desenfoca lo que queda detrás. Con un relleno casi transparente, parece vidrio.'],
`canvas 640x210 #dfe9e6 pad=24
circle 150 tomato at=440,20
row *x* gap=18
  col *x* white r=20 shadow=inset,6,14,#00000055
  col *x* white r=20 shadow=8,20,#00000040
  col *x* white r=30 corner=squircle stroke=4,teal
  col *x* white r=26 corner=scoop
  col *x* #ffffff66 r=20 blur=12 stroke=1,white`,
[['r=12','las cuatro esquinas; `r=20,0,20,0` va de a una, desde arriba a la izquierda'],['corner=','`round`, `squircle`, `ios`, `bevel`, `scoop` o `notch`'],['smooth=.6','suaviza el comienzo de la curva'],['stroke=2,#ccc','borde: grosor y color'],['shadow=4,12,#0004','sombra: baja 4, se difumina 12'],['shadow=inset,4,12,#0004','sombra hacia adentro'],['blur=20','desenfoca lo de atrás; `sat=1.6` además aviva sus colores']]],
['Trazos: guiones, flechas y contornos',['A un `stroke` se le pueden sumar opciones: `dash` lo corta en guiones, `tip` y `tail` le ponen puntas, `taper` le cambia el grosor a lo largo y `side` elige de qué lado del borde va.','También sirve en un texto: el contorno queda por fuera de la letra. Con `none` como relleno, la letra queda hueca.'],
`canvas 640x250 white pad=24 gap=18
row *x* gap=18
  col *x* #fff6dc r=16 stroke=3,tomato dash=12,8
  col *x* #e3f3ee r=16 stroke=5,teal dash=dots
  col *x* none
    path "M8 60C50 0 90 90 140 24" *x* vb=150,90 stroke=4,navy tip=arrow tail=dot
  col *x* none
    path "M8 60C50 0 90 90 140 24" *x* vb=150,90 stroke=14,tomato taper=0,1,0
row gap=40 align=center
  text "Contorno" 64 w=800 gold stroke=5,navy
  text "Hueco" 64 w=800 none stroke=2,teal`,
[['dash=12,8','guion y hueco; `dash=dots` son puntos'],['cap=','los extremos: `round`, `butt` (rectos) o `square`'],['join=','las uniones: `round`, `miter` (en punta) o `bevel` (cortadas)'],['side=','el borde va `in` (adentro), `center` o `out` (afuera)'],['taper=0,1,0','grosor a lo largo: empieza fino, engorda y termina fino'],['tip=arrow','punta al final, en un `path` o un `arc`: `arrow`, `open`, `dot` o `bar`; `tail` es la del comienzo']]],
['Formas y fotos',['Hay `circle`, `triangle`, `hexagon`, `star` y `poly`; `path` acepta trazados de SVG. Una foto se nombra con `@` y rellena cualquier forma, incluso letras.','`img` respeta las proporciones de la foto en el lado que tenga `_`.'],
`canvas 640x200 white pad=20
row *x* gap=18 align=center
  img @gata.jpg _x150
  circle 150 @cafe.jpg
  star 150 gold r=6
  path "M12 21C4 14 2 10 5 6S11 5 12 8C13 5 16 3 19 6S20 14 12 21Z" 110x110 tomato`,
[['sides=8','lados de un `poly`'],['inner=.45','qué tan hundida es una `star`'],['fit=','cómo entra la foto: `cover`, `contain`, `fill`, `none` o `down`'],['pos=.5,0','qué parte se ve, de 0 a 1'],['zoom=1.3','acerca la foto'],['clip','recorta lo de adentro con la forma del elemento'],['vb=24','en un `path`, el tamaño del dibujo original (el `viewBox`)']]],
['Arcos: anillos y tortas',['`arc` dibuja una parte de un círculo. `from` y `to` dicen dónde empieza y dónde termina, en grados o en porcentaje, desde arriba y en el sentido del reloj.','Si solo tiene borde (`stroke`), es un anillo de progreso. Si tiene relleno, es una porción de torta, y con `inner` queda hueca. Lo que escribas adentro va centrado.'],
`canvas 640x220 white pad=24
row *x* gap=40 align=center justify=center
  circle 160 stroke=18,#e3ebe8
    arc 160 to=72% stroke=18,teal
      text "72 %" 32 w=800
  col 160x160
    each "0|45|teal" "45|80|gold" "80|100|tomato"
      arc 160 from=$1% to=$2% $3 stroke=3,white at=0,0
  col 160x160
    each "0|45|teal" "45|80|gold" "80|100|tomato"
      arc 160 from=$1% to=$2% $3 inner=.6 at=0,0`,
[['to=75%','hasta tres cuartos de vuelta; es lo mismo que `to=270`'],['from=-90 to=90','la mitad de arriba'],['inner=.6','el hueco de una porción: 60 % del radio']]],
['Ubicar y girar',['`at=x,y` saca un elemento del orden y lo pone donde digas, contando desde la esquina del que lo contiene. `r` y `b` cuentan desde la derecha y desde abajo; `c`, desde el centro.','`rot`, `scale` y `skew` giran, agrandan e inclinan, con todo lo que haya adentro.'],
`canvas 640x210 #dfe9e6
col 110x60 white center at=20,20
  text "20,20" 18 mono
col 110x60 white center at=c,c
  text "c,c" 18 mono
col 110x60 white center at=r20,b20
  text "r20,b20" 18 mono
col 110x60 gold center at=c-200,c30 rot=-12
  text "rot=-12" 18 mono`,
[['origin=0,0','el punto fijo del giro, de 0 a 1; lo normal es el centro'],['scale=1.2','agranda; `scale=-1,1` refleja'],['skew=10,0','inclina'],['matrix=','la matriz de CSS, con 6 números o con 16 para dar perspectiva']]],
['Repetir y poner nombres',['`each` dibuja lo que tiene adentro una vez por cada texto. La barra separa los datos, que se usan como `$1`, `$2` y así hasta `$9`.','`let` le pone nombre a un valor para usarlo donde quieras, también dentro de un texto: con `let nombre "Ana Paz"` puedes escribir `"Hola {$nombre|w=800}"`. Una línea que empieza con `//` es un comentario.'],
`let marca #1d4b44
canvas 640x170 white pad=20
row *x* gap=12
  // un dato por tarjeta: nombre y valor
  each "Rápido|4 ms" "Chico|211 KB" "Incluye|5 fuentes"
    col *x* $marca r=12 pad=16 justify=between
      text "$1" 18 #cfe3dd
      text "$2" 28 w=800 white`],
['Datos de afuera: un diseño, muchas imágenes',['Lo que escribes con `let` puede ser solo una muestra. En «Agregar datos», debajo de la imagen, cada nombre pasa a ser una columna y cada fila es una imagen. También puedes abrir un archivo CSV: su primera fila tiene que traer los nombres.','Con el programa se hacen todas de una vez: `trazo -D datos.csv entrada.tz \'salida/$nombre.png\'`. Para un solo valor alcanza con `trazo -v nombre="Luis Sosa" entrada.tz luis.png`. Los datos se dibujan tal cual: unas comillas o una llave no rompen el diseño. Como no sabes cuánto van a medir, ponles `fit=` o `lines=`.','En esta página, la pestaña «Variables» de «Fuentes y fotos» hace lo mismo que `-v`: le das un valor a un nombre y vale para todos tus diseños.'],
`let nombre "Ana Paz"
let sector "Platea"
let color #1d4b44
canvas 640x200 $color pad=28
text "Entrada" 18 #ffffffcc
text "$nombre" 52 w=800 white fit=1 *x_
spacer
text "$sector" 24 white`,
[['-v nombre=Ana','reemplaza un valor; se puede repetir'],['-D datos.csv','una imagen por fila; acepta comas, punto y coma o tabulaciones'],["'salida/$nombre.png'",'el nombre de cada imagen, siempre entre comillas simples'],['-d salida','en lugar de eso, las numera'],['Precio final','una columna con espacios se usa como `$precio_final`']]],
['Componentes: crear tus propios elementos',['`def` le pone nombre a un grupo de elementos. Después ese nombre se usa como un elemento más, en cualquier parte del diseño, y los datos que le pasas llegan como `$1`, `$2` y así hasta `$9`.','Se diferencia de `each` en que no repite en un solo lugar: lo pones donde haga falta. Recibe datos, pero no elementos adentro. Un componente puede usar otros.'],
`def persona
  row gap=12 align=center
    circle 48 $3 center
      text "$1" 20 w=800 white
    text "$2" 22
canvas 640x210 white pad=24 gap=16
persona "A|Ana Paz|teal"
row gap=40
  persona "L" "Luis Sosa" tomato
  persona "M" "Mora Gil" royalblue`,
[['persona "A|Ana"','los datos separados con barras'],['persona "A" "Ana"','lo mismo, con cada dato entre comillas']]],
];
