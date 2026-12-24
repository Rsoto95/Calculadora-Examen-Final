# La tienda de SotoCoins: el catálogo (2026-12-10)

Plan: `~/.claude/plans/estaba-pensando-en-que-vast-flute.md`. El catálogo completo vive en la **mini PC** del dueño (`ssh elvergalarga`).
Oracle solo tiene la rotación de la semana y lo que un jugador pidió.

## Piezas
- **`importer.py`** (mini PC, `~/tienda/codigo`). Junta skins de varias fuentes, las revisa y escribe:
  - `~/tienda/catalog.json`;
  - `items/<id>.skn`;
  - `thumbs/<id>.jpg`;
  - `state.json`, con cada mod revisado y por qué se rechazó.
  - Fuentes:
    - GameBanana: la categoría Skins de Smash Ultimate, por su API pública.
    - La bandeja `~/tienda/entrada/`. Ahí va un `.zip` más un `.txt` con el mismo nombre y una línea `autor | link | nombre | rareza`; nombre y rareza son opcionales. Si se deja un `.jpg` con el mismo nombre, se usa de portada. Lo que entra se mueve a `entrada/hecho/`. Si algo se rechaza, aparece un `.motivo` con la razón.
- **`sync.sh`** (mini PC, cada 15 min). Conexión de salida a Oracle como el usuario `tienda`. Su llave solo puede usar rsync dentro de `/var/lib/ssbu-shop` (rrsync).
  - Baja `wanted.txt`.
  - Sube `catalog.json`, las miniaturas y las skins pedidas.
  - Deja `latido.txt`, que el lobby usa para las alertas.
- **`instalar.sh`**: copia todo a `~/tienda/codigo`, baja `7zz` (7-Zip para Linux, abre .7z y .rar) y pone el crontab. No necesita sudo.
- **Lobby** (`tools/net/shop.py`, `ssbu_lobby.py --shop-dir /var/lib/ssbu-shop`):
  - Arma la rotación del lunes desde el jueves y pide sus archivos en `wanted.txt`.
  - Publica lo que llegó.
  - Borra skins viejas de Oracle cuando pasan de 5 GB (la mini PC las guarda todas).
  - Sirve `/shop/item/<id>.skn`, `/shop/thumb/<id>.jpg` y `/shop.json`.

## Reglas de una skin (nunca puede cambiar la pelea, solo cómo se ve)
- **Permiso.**
  - GameBanana pone por defecto CC BY-NC-ND 4.0, que permite compartirla sin cambios, sin cobrar y con crédito. Eso es lo que hace la tienda.
  - Se rechaza si el autor marcó "no" a redistribuirla, o si su descripción pide no resubirla.
  - `--strict` solo acepta un "sí" explícito.
  - Cada item guarda `license`: `cc`, `permiso` o `a mano`.
- **Sin contenido para adultos.** Un solo personaje.
- **Solo estos archivos:**
  - `fighter/<p>/model/**/cNN/` con extensión `.nutexb`, `.numatb`, `.numdlb`, `.numshb`, `.numshexb` o `.nuhlpb`.
  - Los retratos `ui/replace/chara/...bntx`.
  - Cualquier otro archivo rechaza el mod entero: esqueleto `.nusktb`, animaciones, `.prc`, efectos, sonido, etc.
  - Un slot agregado (c08 en adelante) sí sirve: el juego lo pone en el color del jugador.
- **Encabezados válidos** y 64 MB como máximo por item.
- **Un mod con varias opciones** (las mismas rutas repetidas en distintas carpetas) se rechaza.
- **En el juego:** si una skin con modelos trae un archivo que el juego no conoce, se descarta completa y el jugador ve los colores normales.

## Comandos (en la mini PC)
    cd ~/tienda/codigo
    python3 importer.py dry --limit 200     # revisa sin bajar nada: cuántas pasan y por qué no pasan las demás
    python3 importer.py run --limit 600     # importa lo nuevo (el cron lo corre a diario; los domingos, todo)
    python3 importer.py stats               # el catálogo por personaje, rareza y fuente, más los motivos de rechazo
    sh sync.sh                              # sincroniza con Oracle ahora

## En Oracle
    sudo -u ssbu-lobby python3 /opt/ssbu-lobby/ssbu_lobby.py --ladder-db /var/lib/ssbu-lobby/ladder.db --shop-dir /var/lib/ssbu-shop --shop-status
    ... --item-retire <id>       # lo único manual: un autor pide quitarla (devuelve las coins a quien la compró)
    ... --coins-give <nombre> <coins>  /  --coins-ledger <nombre>

## Alertas
Una vez al día el lobby escribe `shop: ALERT ...` en su journal en estos casos:
- la mini PC lleva más de 3 días sin latido;
- el disco de Oracle pasa del 80 %;
- no entra ninguna skin nueva en 30 días.

`--shop-status` muestra lo mismo.

## Anuncio del lanzamiento (cuando la tienda pase a main)

No se publicó antes porque un anuncio sale a todos al guardarlo, y la tienda estaba solo en la rama de prueba.
El día que se fusione a main, en https://sotosmashclub.com/tournaments, panel **Anuncios en el juego**, crear uno con:

- Título: `¡Llegó la tienda SotoCoins!`
- Subtítulo: `Skins nuevos cada lunes. Ranked Room > Y > R. Y reta con monedas: moneymatch`
- Estilo: dorado; sin torneo; "hasta": 7 días después.

Las guías (es/en) ya tienen la sección "Paso 9 / Step 9": al fusionar, quitar el aviso "EN PRUEBA / TESTING" y reimprimir los PDF.

### Reparación de Gustavo (710)

En la máquina del catálogo, pausa el importador y la sincronización. Desde el
repositorio, comprueba primero el paquete y luego aplica el cambio.

```sh
python3 tools/shop/repair_gustavo.py ~/tienda
python3 tools/shop/repair_gustavo.py ~/tienda --apply
```

La herramienta verifica el SHA-256 original, guarda una copia de ambos archivos
en `~/tienda/gustavo-710-backup/` y actualiza `items/710.skn` y `catalog.json`.
Si se interrumpe entre los dos cambios, repite el segundo comando antes de
reanudar la sincronización y el importador. Para revertir el cambio antes de
reanudar, restaura ambos archivos desde esa copia.

### Reparación de 64 Fox morado (3480)

El modelo compartido está en el paquete c00. La herramienta lo identifica por
SHA-256 en el catálogo local y añade la malla a c02 sin modificar c00, los
retratos ni las texturas. No requiere descargas.

En la máquina del catálogo, pausa la importación y la sincronización. Desde la
raíz del repositorio, verifica la reparación y luego aplícala.

```sh
python3 tools/shop/repair_fox.py ~/tienda
python3 tools/shop/repair_fox.py ~/tienda --apply
```

Se guardan los originales en `~/tienda/fox-3480-backup/`. Si se interrumpe
la escritura, repite el segundo comando antes de reanudar los procesos. Para
revertir, restaura `items/3480.skn` y `catalog.json` desde esa copia antes de
reanudar. Actualiza también `~/tienda/codigo/importer.py` con la versión de
este repositorio para conservar la malla al volver a importar el mismo archivo.
