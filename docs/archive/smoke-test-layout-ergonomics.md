# Smoke test — layout ergonomics (sesión 27)

UI-only; copiar `host/data/ui/` a `%ProgramData%\obs-studio\plugins\spectra-obs\data\ui\`
y relanzar OBS (cierre limpio). Verificar en el panel Spectra:

- [ ] Arrastrar el divisor izquierdo del inspector: la lista y el inspector se reparten el ancho.
- [ ] Arrastrar el divisor superior del panel inferior: crece/mengua; buses y timeline hacen scroll dentro.
- [ ] Toggle "Inspector": oculta y muestra el panel lateral; el divisor desaparece con él.
- [ ] Toggle "Bottom panel": oculta y muestra el panel inferior.
- [ ] Cerrar y relanzar OBS: tamaños y visibilidad se conservan (persistencia localStorage del panel CEF).
- [ ] Target de un audio: se ven principio y final de la ruta (ellipsis en medio); columna más estrecha.
- [ ] Arrastrar una cue arriba/abajo: línea indicadora entre filas; al soltar reordena.
- [ ] Arrastrar una cue sobre la cabecera de un grupo: entra dentro del grupo.
- [ ] Arrastrar una cue de dentro de un grupo a una posición de nivel superior: sale del grupo.
- [ ] Un solo undo deshace cada arrastre completo.
- [ ] Arrastre no dispara sobre botones de fila (▶/❚❚/■) ni sobre el chevron de grupo; el doble-click de edición sigue funcionando.
