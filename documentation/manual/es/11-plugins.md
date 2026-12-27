# Plugins

Spectra se puede ampliar con plugins: programas pequeños que añaden un panel propio, una
sección en los ajustes o un comportamiento que reacciona a tu show. Son opcionales, y
Spectra funciona completo sin ninguno.

Esta página explica cómo usarlos. Si quieres *escribir* uno, consulta
[`plugin-api.md`](../../plugin-api.md) (en inglés).

## Instalar uno

Un plugin es una carpeta. Cópiala en la carpeta `plugins` de Spectra, que se crea la
primera vez que Spectra arranca:

| OBS | Carpeta |
|-----|---------|
| Instalado, o de Steam | `%APPDATA%\obs-studio\plugin_config\spectra-cue-obs\plugins` |
| En un Mac | `~/Library/Application Support/obs-studio/plugin_config/spectra-cue-obs/plugins` |
| Portable | `<carpeta de OBS>\config\obs-studio\plugin_config\spectra-cue-obs\plugins` |

No es la carpeta de plugins de OBS: esa es para los plugins del propio OBS, como Spectra.

Desinstalarlo es borrar la carpeta: un plugin guarda sus datos dentro de ella, así que no
deja nada en ningún otro sitio.

Copiar una carpeta **no** lo pone en marcha. No se ejecuta nada hasta que lo activas.

## Activar uno

![Ajustes, Plugins: un plugin instalado, con Activar y Recargar](../../images/es/settings-plugins.png)

**Ajustes → Plugins** enumera todo lo instalado, con su nombre, versión, autor y
descripción, y los botones **Activar** / **Desactivar** y **Recargar**.

Un plugin que no se puede cargar también sale en la lista, atenuado y **con el motivo**: un
manifiesto que no se entiende, un archivo de entrada que no está, un plugin hecho para un
Spectra más nuevo, o uno que necesita una capacidad que esta versión no tiene. Nunca
desaparece sin decir nada.

Qué plugins están activados se recuerda para **esta instalación de OBS**, no para el show.
Abrir el show de otra persona nunca pone en marcha programas en tu equipo.

### Solo desde el equipo donde está OBS

Activar, desactivar y recargar plugins solo se puede hacer desde el panel del equipo del
show. En un panel abierto desde otro dispositivo esos controles salen desactivados: la
lista se ve, pero no se puede tocar. Cambiar qué programas se ejecutan en el equipo del
show no es algo que deba hacerse por la red.

## Recargar uno

**Recargar** vuelve a leer el plugin del disco sin reiniciar OBS. Es para quien lo está
desarrollando: edita el archivo, pulsa recargar y mira el cambio.

Al recargar se cierra todo lo que el plugin tenía abierto y se retira todo lo que hubiera
registrado en Spectra; la copia nueva vuelve a preparar lo suyo.

## Cuando un plugin falla

**Un plugin que falla no se desactiva solo.** El fallo se escribe en la pestaña
**Registro** con el nombre del plugin delante y, si lo que falló era una vista, un aviso la
sustituye mientras el resto del panel sigue funcionando.

Es a propósito. Un programa que se apaga solo en mitad de una función, sin que nadie lo
pida, te quita algo que estabas usando en el peor momento. Spectra te lo dice y te deja
decidir.

## Modo seguro

Si un plugin deja el panel inutilizable, ábrelo con `?safe=1` al final de la dirección:

```
http://127.0.0.1:<puerto>/?safe=1
```

En un navegador del equipo donde está OBS; el puerto es el de **Ajustes → Red**, 4470 si no
lo has cambiado.

El panel arranca sin ningún plugin en marcha. Los botones de la sección Plugins siguen
funcionando, así que puedes desactivar el que da problemas y después recargar con
normalidad.

Una cosa a tener en cuenta: el modo seguro afecta a **ese panel**, no al equipo. Si un
plugin ya le había pedido a Spectra que mantuviera algo funcionando en segundo plano, como
una nota MIDI unida a GO, eso sigue activo, porque vive en OBS y no en el panel. Para
detenerlo hay que desactivar el plugin.

## Qué pueden hacer los plugins

Un plugin que instalas se ejecuta con los mismos privilegios que Spectra. Puede leer y
escribir archivos, ejecutar programas y abrir conexiones de red y puertos serie. Puede
hacer todo lo que tú puedes hacer desde el panel.

No hay un sistema de permisos, y es una decisión, no un olvido: el control que cuenta es
elegir qué instalas, además del interruptor y del modo seguro. Instala plugins en los que
confíes, como harías con cualquier otro programa en el equipo del show.

Aun así hay dos límites que siempre se aplican:

- Lo que toca **este equipo** (archivos, programas, puertos serie) se rechaza si la
  petición llega desde un panel por la red. Solo puede pedirlo un panel en el equipo donde
  está OBS.
- Todo lo que abre un plugin se cierra al desactivarlo, incluidos los programas que haya
  iniciado.
