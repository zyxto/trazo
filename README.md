# Trazo

Prototipo de motor de diseño 2D para agentes de IA. Un solo núcleo en C sin dependencias (`src/engine.c`, `src/kern.c`, `src/shape.c` y `src/img.c`) que compila a:

- `out/trazo`: binario estático para Linux x86-64, 211 KB. Los bucles calientes (`kern.c`) van en dos versiones, SSE2 y AVX2, y se elige una al arrancar; todo lo demás va una sola vez. `build.sh` falla si pasa de 524.288 bytes.
- `out/trazo.wasm`: el mismo motor para navegador o servidor, 281 KB, sin JavaScript de apoyo.

Las tipografías van adentro, empaquetadas (Inter 400/600/800, JetBrains Mono e Instrument Serif, licencia SIL OFL): letras latinas de toda Europa y del vietnamita, flechas, `✓ ✗ ★ ●`, signos matemáticos y monedas; la monoespaciada trae además líneas para tablas. Para lo demás, cada quien agrega las fuentes que necesite (ver «Fuentes propias»).

## Uso

```sh
./build.sh                                   # necesita clang y wasm-ld
out/trazo ejemplos/og.tz og.png              # dibuja e informa problemas
out/trazo -b ejemplos/og.tz og.png           # además, la caja de cada elemento
out/trazo -q -d salida -j 8 lote/*.tz        # muchos a la vez
out/trazo -f Cairo.ttf ...                   # suma una fuente; se usa con font=Cairo
out/trazo -f mis-fuentes/ ...                 # o una carpeta entera
out/trazo -f system ...                       # o las instaladas en el equipo
node web/build.mjs                            # out/demo.html: los ejemplos y un playground
out/trazo -v nombre="Ana Paz" t.tz ana.png   # un valor desde afuera, en lugar del let
out/trazo -D gente.csv t.tz 'salida/$nombre.png'   # una imagen por fila de la tabla
out/trazo -i fotos ejemplos/fotos.tz f.png    # carpeta de imágenes; se usan con @gata.jpg
out/trazo -i fotos ejemplos/girar.tz g.png    # rotación, recortes y matrix
out/trazo -i logo=marca.png ...              # o una por una, con el nombre que quieras: @logo
out/trazo spec                               # el lenguaje completo, para dárselo al agente
out/trazo --bench 400 ejemplos/og.tz         # tiempos
```

`-` lee de la entrada estándar o escribe en la salida estándar.

Desde JavaScript: `input()` da la dirección donde copiar el texto en UTF-8 (hasta 1 MB); `render(p, largo, revisar)` devuelve los píxeles RGBA (`w()`, `h()`, `stride()` en píxeles) y `png(p, largo, revisar)` el archivo (`outlen()`). Devuelven 0 si hay error. `report(cajas)` y `msglen()` dan el informe. `addfont(nombre, largo, datos, largo)` suma una tipografía; los datos tienen que quedar en memoria (0 = bien, 1 = no es una tipografía, 2 = no es TrueType, 3 = nombre inválido). `addimage(nombre, largo, datos, largo)` hace lo mismo con una imagen (0 = bien, 1 = dañada o desconocida, 2 = formato no soportado, 3 = nombre inválido o más de 64).

## Fuentes propias

El repositorio no trae fuentes, aparte de las que van dentro del binario. `-f` se puede repetir y acepta:

- **Un archivo:** `-f Cairo.ttf` (se usa con `font=Cairo`) o, con el nombre que quieras, `-f titulo=Cairo.ttf` (`font=titulo`).
- **Una carpeta:** `-f mis-fuentes/`, con sus subcarpetas.
- **Las del sistema:** `-f system`. Busca en las carpetas de fuentes de Linux, las tuyas y las de todo el equipo.

En una carpeta o en el sistema, `font=noto-sans-hebrew` encuentra `NotoSansHebrew-Regular.ttf`: no importan mayúsculas ni guiones, y para otro estilo se escribe completo, `font=noto-sans-hebrew-bold`. Si no hay un archivo con ese nombre, mira el que la fuente lleva escrito adentro. Los archivos solo se leen cuando un diseño los nombra o cuando usa una letra que ninguna otra fuente tiene; en ese caso elige primero las de estilo normal y ancho variable. Con `-f system`, el mismo diseño puede salir distinto en otro equipo: para un resultado fijo conviene pasar el archivo.

Sirven las fuentes con contornos TrueType (`.ttf`, `.ttc`). Para emoji en color hace falta una COLR versión 0, como [Twemoji Mozilla](https://github.com/mozilla/twemoji-colr/releases). `NotoColorEmoji.ttf`, la que traen muchas distribuciones, es de mapas de bits y no sirve. Las de `ejemplos/mundo.tz` están en Google Fonts: Cairo, Noto Nastaliq Urdu, Noto Sans Hebrew y Noto Sans Thai.

## Página de ejemplos y playground

`node web/build.mjs [carpeta de fuentes]` arma `out/demo.html`, un solo archivo que se abre con doble clic y dibuja todo con `trazo.wasm`. Muestra los ejemplos (uno, `talleres`, con su tabla: `ejemplos/talleres.csv`), el lenguaje explicado en dos versiones (para personas, en `web/guia.js`, y para agentes, que es `src/spec.txt`) y un editor en vivo, donde se pueden sumar fuentes, fotos y tablas CSV, incluidas las fuentes instaladas en Chrome y Edge.

«Fuentes y fotos» trae además tipografías de [Fontsource](https://fontsource.org) y fotos de [Picsum](https://picsum.photos): se tocan y se ven en el diseño al momento. Es solo de la página, y se conecta a internet recién cuando se abre ese panel o un diseño usa algo ya elegido; el motor sigue sin red. En el código quedan como `font=poppins-800` o `@picsum-237`.

La pestaña «Variables» de ese panel es el `-v` de la página: se le da un valor a un nombre y cualquier diseño del playground lo usa con `$nombre`, en lugar de su `let` y de la columna de la tabla que se llame igual. Muestra en qué líneas se usa y el comando equivalente. Los ejemplos de la portada no cambian, y quedan guardadas en el navegador.

Las fuentes y fotos que agregas forman tu colección, que se guarda en el navegador. A cada una se le puede cambiar el nombre (`font=titulo`, `@portada`), y los diseños que la usan se actualizan solos; al quitarla, sale también del diseño abierto, y se puede deshacer. Las que vienen incluidas no se renombran ni se quitan, porque las usan los ejemplos. Para dibujar ese diseño con el binario hay que tener los archivos y pasarlos con el mismo nombre: `-f titulo=Poppins-ExtraBold.ttf -i portada=foto.jpg`.

Las fuentes de la carpeta (`fonts/extra` si no se indica otra) quedan dentro de la página; sin ellas, los ejemplos que las usan dicen cuáles faltan.

## Errores y avisos

Si un diseño tiene errores, el informe los trae todos juntos (hasta 20), cada uno con su línea y una sugerencia:

```
error L2 unknown key "gpa", did you mean gap?
error L2 unknown key "padding", did you mean pad=8?
error L5 unknown word "crimsn", did you mean crimson?
error L9 bad value "align=middle" (align=start, center, end or stretch)
```

Entiende también los nombres de CSS y de otros lenguajes (`border-radius`, `fontSize`, `div`). Cuando el nombre de un elemento está mal, sigue como si fuera el más parecido, para revisar el resto. Un error que `each` repite sale una sola vez. `missing-glyph` dice qué caracteres faltan.

## Texto con estilos

`text "Precio {gratis|w=800 #e4002b} para siempre" 32`: lo que va entre llaves, después de la barra, cambia solo esa parte. Acepta tamaño, color, degradado o foto, `w=`, `ls=`, `font=`, `bg=`, `mono`, `serif`, `underline` y `strike`, y se pueden anidar.

- **Fondo, subrayado y tachado:** `bg=#ffe14a`, `underline` y `strike`, para una parte o para el texto entero. El fondo se dibuja detrás de todas las letras y cuenta para el aviso de contraste.
- **Cortar:** `lines=2` deja dos líneas y termina en «…». `fit=2`, en cambio, achica la letra. Con `-b`, el informe marca `cut` en los textos cortados.
- **Líneas:** el texto se parte como uno solo, y cada línea crece según su letra más grande. `fit=` achica todo en proporción.
- **Llaves comunes:** `{"a": 1}` se dibuja tal cual, porque no tiene barra. Para escribir `{a|b}` va `\{a|b}`.
- **En `each`:** las barras dentro de las llaves no separan campos.
- **Un degradado** se extiende por toda la caja del texto, no solo por la parte pintada.
- **Emoji:** tipografías COLR versión 0, dibujadas como contornos, así que salen nítidas a cualquier tamaño o giro. No sirven las de mapas de bits (CBDT, sbix) ni COLR versión 1. Con opacidad, cada capa del emoji se vuelve transparente por separado.

## Datos de afuera (`-v` y `-D`)

Un `let` puede ser el valor de muestra: con eso se diseña, y al usarlo se reemplaza.

```sh
out/trazo -v nombre="Luis Sosa" -v color=teal entrada.tz luis.png
out/trazo -i fotos -D ejemplos/talleres.csv ejemplos/talleres.tz 'salida/$titulo.png'
out/trazo -j 8 -d salida -D productos.csv ficha.tz afiche.tz     # ficha-001.png..., afiche-001.png...
out/trazo -D productos.csv ficha.tz                              # solo revisa, sin escribir nada
```

- **La tabla:** CSV en UTF-8 con comas, punto y coma o tabulaciones, como lo guarda una planilla. La primera fila trae los nombres: no importan las mayúsculas, y `Precio final` se usa como `$precio_final`. `-D -` la lee de la entrada estándar. Hasta 64 MB, un millón de filas y 192 columnas.
- **Son datos, no código:** comillas, llaves, `|`, `\` y `$` se dibujan tal cual, así que un dato no puede romper el diseño ni cambiarlo. Una celda vacía queda vacía: no vuelve al valor de muestra.
- **Nombres de archivo:** van entre comillas simples, para que la terminal no toque el `$`. Las barras de un dato se cambian por guiones, así que no puede salirse de su carpeta. Las carpetas que falten se crean. Si dos filas darían el mismo archivo, avisa antes de dibujar nada.
- **Informe:** solo habla de las filas con errores o avisos (las primeras 20), con la línea de la tabla, y cierra con un total. Avisa qué columnas no usa el diseño, y `no value for "$x"` cuando a un texto le falta un dato. Un `-v` que el diseño no nombra da un aviso, con sugerencia.
- **`-v` junto con `-D`** vale para todas las filas y gana sobre la columna del mismo nombre.
- **Fotos:** con `-i carpeta/`, cada fila puede pedir la suya, sin límite de cantidad en total: las que hace más que no se usan dejan lugar a las nuevas.

Desde JavaScript: `setvalue(nombre, largo, valor, largo, avisar)` antes de `render` o `png`, y `setvalue(0,0,0,0,0)` para olvidar todos. Los textos tienen que quedar en memoria. `unused(i)` dice si el último diseño no usó el valor número `i`.

## Nombres y componentes

`let nombre "Ana Paz"` guarda un valor y `$nombre` lo usa en cualquier parte, también dentro de un texto (`"Hola {$nombre|w=800}"`): ahí las comillas del valor no cuentan.

`def` arma un elemento propio:

```
def ficha
  col *x_ white r=16 pad=20
    text "$1" 18
    text "$2" 30 w=800
row gap=16
  ficha "Rápido|2 ms"
  ficha "Chico" "211 KB"
```

- Los datos llegan como `$1` a `$9`, separados con barras o cada uno entre comillas.
- Se puede definir antes o después de usarlo, y un componente puede usar otros. No recibe elementos adentro ni atributos sueltos: todo lo que cambia entra como dato.
- Los errores y avisos señalan la línea de la definición.

## Por qué es rápido

1. Bandas de 8 filas: se dibujan, se filtran y se comprimen mientras siguen en caché. No hay imagen completa en memoria al generar un PNG.
2. Una fila igual a la de arriba no se dibuja: se copia, y en el PNG se escribe como ceros.
3. Un degradado lineal es una sola tira de color; cada fila es la misma tira corrida.
4. El rasterizador le pasa al compresor la distancia exacta a la que se repite cada fila, así no tiene que buscarla. El compresor solo acepta repeticiones de 8 bytes o más: las cortas tardan más en escribirse que lo que ahorran, y sin ellas el archivo sale más chico.
5. Las sombras se calculan con fórmula, sin desenfocar una imagen, y las cajas iguales comparten la suya. Las esquinas cuestan según su borde, no según su radio.

6. Solo lo que se repite por píxel está vectorizado a mano. El resto se compila para ocupar poco: que ocupe menos también lo hace entrar mejor en caché.

## Por qué pesa poco

- El motor existe una sola vez. Las dos versiones de los núcleos suman unos 32 KB antes de empaquetar.
- El ejecutable se desempaqueta solo al arrancar. En el archivo quedan sin comprimir nada más que el arranque, el desempaquetador (2 KB) y las tipografías; el resto pasa de 263 a 153 KB. Cuesta unos 0,6 ms por proceso. Con `PACK=0 ./build.sh` sale sin empaquetar (328 KB, arranca antes): conviene para pasarle un depurador, para miles de diseños mínimos con un proceso cada uno, o en sistemas que no dejan que un programa escriba su propio código (SELinux estricto, `MemoryDenyWriteExecute` de systemd). Algunos antivirus desconfían de los ejecutables empaquetados.
- El formato es propio (`src/pack.c` escribe, `src/unpack.c` lee): LZ77 con los literales en cuatro flujos Huffman que se leen a la vez, y las repeticiones y distancias en otros dos. Comprime un poco más que Deflate y se abre unas tres veces más rápido. Las llamadas se guardan con la dirección de destino, que se repite, en lugar de la distancia.
- Las cinco tipografías ocupan 56 KB; los archivos TTF, 322. No se comprime el archivo, sino lo que dice (`src/type.c`). Las letras compuestas se guardan como sus piezas (`á` es `a` más un acento), el interletrado por clases, e Inter 600 y 800 como la misma letra de Inter 400 y cuánto se mueve cada punto. Cada número de un contorno se predice a partir de los vecinos y se guarda solo la sorpresa, con un codificador aritmético. No se pierde nada: contornos, anchos e interletrado son idénticos a los de los TTF.
- Las letras se dibujan a medida que los textos las piden, primero las más comunes. Eso cuesta la primera vez: unos 0,3 ms por proceso con una fuente y alrededor de 1 ms con las cinco, más que con las fuentes solo empaquetadas; en WASM, unos 3 ms en la primera imagen. Las letras poco comunes van al final, así que la primera que aparece obliga a dibujar las anteriores: hasta 2 ms más por familia. Después no hay diferencia. Las fuentes que se agregan con `-f` se leen del archivo, sin pasar por acá.
- Para cambiar las incluidas: `python3 bench/fontpack.py bench/ttf/{inter-400,inter-600,inter-800,jetbrains-mono,instrument-serif}.ttf` (necesita fontTools y haber corrido `build.sh`) escribe `src/fonts.c`, y solo si al leerlo sale lo mismo que en los archivos.
- Las funciones que casi no pesan en el tiempo se compilan solo para ocupar poco (`LEAN`, `SMALL`); para saber cuáles, se midió.

## Composición, esquinas y vidrio

- **Composición:** `row` y `col` equivalen a flexbox (con `wrap`, pesos `2*`, `self=`); `grid` a CSS Grid (pistas en píxeles, proporcionales, por contenido o automáticas con `220+`; `span`, `cell`). Dos diferencias a propósito con CSS: `2*` es el doble exacto aunque haya relleno interno, y una caja `*` dentro de un contenedor sin alto fijo conserva la altura de su contenido. No hay áreas con nombre ni subgrid.
- **Tamaños que se adaptan:** `_` mide lo que mida el contenido (el «Hug» de Figma) y `*` ocupa lo que quede («Fill»). `minw=`, `maxw=`, `minh=` y `maxh=` les ponen límites en píxeles, con las reglas de CSS: si se contradicen gana el mínimo, y cuando un `*` llega a su tope lo que sobra se reparte entre los demás. Un `*` con tope se alinea como diga `align=`, igual que `width:100%; max-width` en CSS. `ejemplos/inmobiliaria.tz` lo usa en la tarjeta del precio.
- **Esquinas:** un radio por esquina y seis formas. `squircle`, `bevel`, `scoop` y `notch` siguen `corner-shape` de CSS. `ios` usa la construcción de suavizado que publicó Figma, al 60 %; se parece a la de Apple, pero Apple no publica su curva exacta.
- **Vidrio:** `blur=` desenfoca lo que hay detrás de la caja (sigma en píxeles, como `backdrop-filter`) y `sat=` lo satura. Toma también lo que queda justo fuera del borde, cosa que Chromium no hace.

## Trazos

`stroke=2,teal` sigue siendo un borde simple. Estas opciones lo cambian, en cualquier elemento; `ejemplos/trazos.tz` las muestra todas.

- **`dash=12,8`** alterna línea y hueco, con hasta 8 medidas; `dash=dots` son puntos. El patrón se estira un poco para entrar una cantidad justa de veces: una línea abierta empieza y termina con un guion entero, y en una forma cerrada cada esquina cae en el medio de uno. SVG, en cambio, lo corta donde caiga.
- **`cap=round|butt|square`** son los extremos y **`join=round|miter|bevel`**, las uniones. Con guiones, los extremos son rectos si no se dice otra cosa, para que cada guion mida lo que dice. `miter` se corta a las 4 veces el grosor, como en SVG.
- **`side=in|center|out`** pone el borde adentro, en el medio o afuera de una forma cerrada. Lo normal es adentro en las cajas y los anillos, afuera en el texto y en el medio en lo demás. El borde nunca ocupa lugar en la composición.
- **`taper=0,1,0`** cambia el grosor a lo largo de la línea, de 2 a 8 valores: 1 es el de `stroke=`.
- **`tip=` y `tail=`** (`arrow`, `open`, `dot`, `bar`) terminan y empiezan una línea; solo en `path` y `arc`. La punta queda justo donde termina el trazado.
- **Texto con contorno:** `stroke=` ahora sirve también en `text`, donde antes no hacía nada. Va por detrás de la letra, así que no la afina; con `none` de relleno quedan letras huecas. El aviso de contraste compara la letra con su contorno. Los emoji en color no llevan.

## Arcos y sombras

- **`arc`** va de `from=` a `to=`, en grados o en porcentaje (`to=75%`), desde arriba y en el sentido del reloj. Solo con `stroke=` es un anillo de progreso de puntas redondas, que queda dentro de su tamaño igual que el borde de un `circle`. Con relleno es una porción de torta, e `inner=.6` la ahueca. Lo que lleva adentro va centrado.
- **`shadow=`** se puede repetir: la primera queda arriba, como en CSS. `shadow=inset,y,blur,color` cae hacia adentro, desde el borde interior. Antes, la última reemplazaba a las demás. El texto no lleva sombra.

## Imágenes

`@nombre` es un relleno más: sirve en cajas, círculos, `triangle`, `hexagon`, `star`, `poly`, trazados propios (`path`), texto y bordes. `img` es un elemento que toma las proporciones de la foto.

- **Encaje:** `fit=cover|contain|fill|none|down` y `pos=x,y`, como `object-fit` y `object-position` de CSS; `zoom=` acerca. Un color en el mismo elemento se ve detrás.
- **Recorte:** `clip` recorta a los hijos con la forma del elemento, sea caja, círculo, polígono o trazado propio. También anidado y girado.
- **Lectores propios** de PNG (todos los tipos, también entrelazado) y JPEG (normal y progresivo, orientación EXIF, CMYK). Un JPEG que se dibuja chico se lee ya reducido.
- **Avisos:** `low-res` cuando la foto queda ampliada más de 1,6 veces.
- **Carpeta:** con `-i carpeta/`, un diseño solo puede pedir archivos de esa carpeta; los nombres no aceptan barras ni empezar con punto. Los enlaces simbólicos que haya adentro se siguen.
- **Límites:** WebP, AVIF, GIF y HEIC no (la página de prueba los convierte con el navegador). Los perfiles de color se ignoran: una foto Display P3 se ve algo menos saturada. Hasta 64 imágenes. Un PNG de más de unos 50 megapíxeles en el binario, o 17 en WASM, se rechaza con un mensaje.

Tiempos en un núcleo a 2,1 GHz, imagen de 4000 × 3000 dibujada a 1200 × 630, sin contar la compresión del PNG: 50 ms la primera vez con JPEG, 114 con JPEG progresivo, 270 con PNG. Después la copia escalada queda guardada y el dibujo entero tarda medio milisegundo.

## Rotación y matriz

`rot`, `scale`, `skew` y `matrix` funcionan en cualquier elemento, y los hijos los heredan. `matrix` acepta los 6 números de `matrix()` de CSS o los 16 de `matrix3d()`, con perspectiva. `origin=x,y` mueve el punto fijo, de 0 a 1.

- **Se transforman los contornos, no los píxeles:** el texto y los bordes salen nítidos a cualquier ángulo o escala. Degradados y fotos se leen a través de la matriz inversa.
- **Sombras, vidrio y recortes** siguen la misma matriz. Lo que queda detrás del observador se corta.
- **Un plano por elemento:** no hay profundidad compartida, como en CSS sin `preserve-3d`. Para armar un cuerpo, cada cara lleva su matriz completa y las caras se dibujan en el orden en que están escritas. Una matriz que aplasta todo (por ejemplo, seis ceros) no dibuja nada; sirve para ocultar las caras de atrás.
- **Avisos:** el informe usa la posición final en el lienzo, y `-b` la agrega después de `on`. El texto girado no se compara con el que no lo está, así que no avisa si se encima.
- **Sin transformación no cambia nada:** esos elementos siguen por el camino anterior, con los mismos bytes.

## Texto complejo (`src/shape.c`)

Implementación propia de lo que en otros motores hace HarfBuzz: unión de letras árabes, ligaduras, marcas y vocales, interletrado, y orden bidireccional. Lee GDEF, GSUB y GPOS del archivo de tipografía.

- **Cubre** latino, griego, cirílico, hebreo, árabe, persa, urdu (también nastaliq), tailandés y lao.
- **No cubre** las escrituras que reordenan sílabas (hindi, bengalí, tamil, jemer, birmano). En ese caso avisa con `unsupported-script`. Tampoco tipografías CFF (.otf) ni WOFF, variaciones de tipografías variables, texto vertical, ni formas propias de cada idioma (`locl` según idioma).
- El tailandés y el lao se parten solo en los espacios: no hay diccionario de palabras.
- Lao, y los cortes de línea en chino y japonés, están escritos pero no se probaron.

Las reglas salen de la especificación OpenType y, donde esta no define, del comportamiento de HarfBuzz, estudiado en su código (licencia MIT antigua, https://github.com/harfbuzz/harfbuzz).

## Qué se comprobó

- Composición: `bench/layout_test.mjs` compara cada caja con Chromium en composiciones al azar. De 2.827 que entran en su lugar, 3 distintas; con mínimos y máximos (`LIM=1`), 4 de 6.006. Son grillas con `span`. Cuando el contenido desborda hay más diferencias (entre 0,2 % y 14 % de las que desbordan, según el anidado). Las cifras anteriores de este punto eran con un sorteo que repetía casos; estas ya no.
- Esquinas y desenfoque, contra Chromium: rellenos de esquina sin diferencias visibles; desenfoque con diferencia media de 0,4 a 1,5 niveles sobre 255 lejos del borde.

- Texto: `bench/shape_test.c` compara glifos, avances y posiciones con HarfBuzz. 720.000 textos al azar en 36 archivos de tipografía, cero diferencias. Tarda en promedio 1,8 veces lo que HarfBuzz, y 5,4 en el peor caso (Gulzar).
- Orden bidireccional: 100.000 textos al azar contra python-bidi, cero diferencias. No se soportan los controles explícitos (LRE, RLI y similares).
- Lectores de imagen: `bench/img_test.py` compara con Pillow. 400 archivos al azar, PNG y JPEG, cero píxeles distintos.
- Escalado: `bench/fit_test.py`, contra el bicúbico de Pillow en 300 casos: diferencia máxima de 3 niveles sobre 255, media de 0,03 en fotos opacas.
- Encajes y recorte: `bench/fit_chrome.mjs`, contra Chromium en 300 cajas al azar: diferencia media de alrededor de 1 nivel sobre 255, concentrada en los bordes.
- Transformaciones: `bench/xf_chrome.mjs`, contra Chromium en 960 casos al azar (rotación, escala, inclinación, `matrix` y `matrix3d` sobre cajas, degradados, bordes, sombras, fotos, recortes anidados, vidrio y texto). Diferencia media de 0,04 a 0,66 niveles sobre 255; en el peor grupo, el texto, el 0,6 % de los píxeles se aparta más de 40 niveles.
- SSE2, AVX2 y WASM dan el mismo PNG byte por byte: cero diferencias en más de 8.000 diseños dibujados al azar, 1.200 de ellos hechos solo de degradados radiales y unos 2.400 llenos de transformaciones.
- La versión compacta contra la anterior (488 KB): 4.900 diseños dibujados y más de 2.900 con errores, en SSE2, AVX2 y WASM, con el mismo PNG y el mismo informe byte por byte. Después se corrigieron en SSE2 y WASM los degradados radiales (algún píxel difería en 1 nivel) y las letras gigantes que WASM salteaba. Los lectores de imagen, 65.000 lecturas de archivos sanos y dañados sin diferencias.
- `bench/fuzz.c` y `bench/img_fuzz.c` con AddressSanitizer y UBSan, sobre esta versión y en las dos variantes de núcleos: 10.000 diseños alterados (4.839 llegaron a dibujarse), 6.000 cargas de tipografías y 20.000 imágenes, casi todas dañadas a propósito, sin fallos. No es una auditoría de seguridad.

- Texto con estilos, colores por nombre, emoji y errores: `bench/lang_test.sh` revisa los informes y que los diseños equivalentes den el mismo PNG. Contra la versión anterior, 2.400 diseños al azar sin nada de lo nuevo: los mismos 1.365 dibujados, con el mismo PNG. `fuzz.c`, con sanitizers, 13.200 diseños alterados, sin fallos. También 250 carpetas de fuentes dañadas a propósito.

- Arcos y sombras: `bench/deco_chrome.mjs`, contra Chromium en 900 casos al azar (anillos, porciones, y hasta cuatro sombras por caja, hacia afuera y hacia adentro). Diferencia media de 0,02 a 0,37 niveles sobre 255.
- Componentes, fondos, cortes, arcos y sombras: contra la versión anterior, 1.600 diseños al azar sin nada de lo nuevo, los 1.404 que se dibujan con el mismo PNG y el mismo informe. Con lo nuevo, 1.200 diseños iguales en SSE2 y AVX2, 312 iguales en WASM, y 3.000 alterados en `fuzz.c`, con sanitizers, sin fallos.

- Trazos: `bench/stroke_chrome.mjs`, contra los `stroke` de SVG en Chromium (595 casos al azar: extremos, uniones, guiones y lados del borde; diferencia media de 0,02 a 0,06 niveles sobre 255). Contra la versión anterior, 1.513 diseños sin nada de lo nuevo: los 1.229 que se dibujan, con el mismo PNG y el mismo informe. Con lo nuevo, 1.000 diseños iguales en SSE2, AVX2 y WASM, y 4.500 alterados en `fuzz.c`, con sanitizers, sin fallos.

- Datos de afuera: `bench/data_test.sh` revisa `-v`, `-D`, los nombres de archivo y los mensajes. `bench/data.mjs` dibuja tablas al azar, llenas de comillas, llaves y saltos de línea, con el programa y con la página: 1.600 tablas, 4.527 imágenes, todas iguales byte por byte. El lector de tablas, 400.000 archivos al azar con sanitizers, sin fallos. Contra la versión anterior, 1.015 diseños sin nada de lo nuevo: el mismo PNG y el mismo informe.

`bench/check.sh` compila las pruebas (`fuzz`, `img_fuzz` y la biblioteca que usa `img_test.py`). Los scripts `bench/*.mjs` usan las rutas de la máquina donde se midió. `bench/kernel.c` es de la versión anterior, con AVX-512.

## Qué falta

WebP y perfiles de color, tipografías .otf y WOFF, idiomas de la India y del sudeste asiático, exportar a SVG o PDF, binarios para ARM, macOS y Windows, servidor MCP.
