# DEVELOPMENT_LOG

[01-01-2027 19:37] Corrección (build .37):
- [x] Corregido el bucle infinito del escaneo al encontrar archivos `.com` con `@` en el nombre: el `continue` saltaba el avance del iterador y el índice crecía sin límite.
- [x] Verificado: escaneo completo de C:, D: y E: (`complete=1`), `config\disk_scan.sqlite` generado y segunda ejecución cargando caché sin reescanear.
- [x] El resumen de finalización ya no usa un popup: se muestra en la ventana principal y se limpia al escribir una nueva búsqueda o iniciar otro escaneo.
- [x] Eliminado el texto secundario debajo de cada resultado (`Detectados`, editor, tipo).
- [x] La ruta de cada resultado se muestra en una segunda línea con fuente a 11 pt.

[01-01-2027] Mejora (build .36):
- [x] Caché de ejecutables con tamaño y fecha de última escritura. `Ctrl+R` hace un escaneo incremental: recorre las carpetas, compara cada ejecutable y clasifica nuevos, modificados y sin cambios.
- [x] La alerta final y el diag muestran archivos vistos, nuevos, modificados y sin cambios. Si el escaneo no termina completo, no reemplaza ni guarda la caché.
- [x] El recorrido de carpetas sigue siendo necesario para detectar archivos nuevos o borrados; la caché evita tratar como nuevos/modificados los ejecutables conocidos sin cambios.
- [x] Probado con árbol temporal: primer escaneo nuevo/igual, segundo con un archivo modificado y otro nuevo; y prueba de round-trip de tamaño/fecha en SQLite.

[31-12-2026 20:10] Mejora (build .28):
- [x] Caché de escaneo en SQLite: `config\disk_scan.sqlite` (y `dist\config\disk_scan.sqlite` al compilar). Si la caché tiene menos de 12 h, al iniciar no se reescanea; `Ctrl+R` fuerza el escaneo completo.

[31-12-2026 20:35] Mejora (build .29):
- [x] Corregida la carga de la caché SQLite: se finaliza el statement antes de leer `apps`, así la caché fresca se usa sin escanear.

[31-12-2026 21:05] Mejora (build .31):
- [x] Durante el escaneo, el pie muestra la cantidad de archivos indexados en lugar de puntos animados.
- [x] Al terminar el indexado se muestra una alerta con la cantidad de archivos indexados y de aplicaciones.
- [x] El escaneo se divide por subcarpetas de cada unidad para usar varios hilos incluso en una sola unidad.
- [x] `build.bat` ahora arranca desde su propio directorio, así compila aunque se lance desde otra carpeta.

[31-12-2026 21:35] Mejora (build .32):
- [x] El contador ahora cuenta todos los archivos procesados, no solo ejecutables; así no se queda plano mientras se recorren carpetas sin executables.
- [x] La alerta final muestra archivos indexados, ejecutables y aplicaciones.

[31-12-2026 23:10] Mejora (build .33):
- [x] Corregido el escaneo que repetía carpetas por junctions/symlinks: ahora se ignoran los reparse points, así el contador no crece sin límite.

[31-12-2026 23:40] Mejora (build .34):
- [x] Añadido seguimiento global de carpetas canónicas: no se escanea dos veces la misma ruta entre tareas/hilos, además de ignorar reparse points.

[31-12-2026 00:20] Mejora (build .35):
- [x] El seguimiento ahora marca también la ruta léxica; así un bucle por un symlink/junction no canónico no deja crecer el contador.

[31-12-2026 20:50] Mejora (build .30):
- [x] Refuerzo de la caché: si la lectura de `apps` termina en error, se descarta la caché y se escanea de nuevo.

[31-12-2026 19:00] Mejora (build .25):
- [x] Al hacer click en la caja de búsqueda se limpia la consulta previa antes de escribir y se dibuja el cursor al final del texto.

[31-12-2026 19:10] Mejora (build .26):
- [x] Los archivos detectados por escaneo se muestran como `nombre (ruta completa)` para distinguir copias con el mismo nombre (por ejemplo, varios `start.bat`). Los `.bat` ya se escaneaban.

[31-12-2026 18:40] Version 1.7 (build .24):
- [x] Pendiente: guardar/restaurar la posición de la ventana. Se agregaron `window_x`/`window_y` en `settings.txt`, se guardan en `WM_MOVE` y se usan al crear la ventana; el cambio de opacidad ya no borra esas claves.
- [x] Build .24 generado.

[31-12-2026 18:25] Version 1.6 (build .23):
- [x] Opacidad por defecto 35; `config/settings.txt` y `dist/config/settings.txt` actualizados.
- [x] Control de opacidad y casilla de iniciar con Windows movidos a la ventana de ayuda; `?` se abre por click y también por hover.
- [x] Eliminada la línea horizontal separadora de la ayuda. La fila completa de “Iniciar con Windows” es clicable y el toggle lee el estado real del registro antes de escribir.
- [x] Apps UWP instaladas agregadas por defecto vía `Get-StartApps`/AUMID con `shell:AppsFolder`; sin duplicar las de `config/apps.txt`.
- [x] Build .23 generado y `dist/CFG-Bar.exe` actualizado.

[31-12-2026 01:25] Pendientes para mañana (CFG-Bar, rama main, commit 3476ae5, build .15 en dist):
- [x] No hay transparencia de acrílico: el build .15 aplica el backdrop DWM (`backdrop acrylic ... set=0`), pero la ventana no se ve transparente. Revisar composición/DWM y validar visualmente.
- [x] Al realizar un cálculo matemático y pulsar ENTER no se guarda el resultado en el portapapeles. Reproducir: calcular, Enter, verificar clipboard.

[31-12-2026 14:20] Opacidad única (build .20):
- [x] Se reemplazó el control de blur por uno de opacidad (0-40): 0 fondo claro con UI, 20 ~50%, 40 opaco.
- [x] Se persistió en `config/settings.txt` como `opacity=20`.
- [x] Verificado con patrón: 0 deja ver el fondo, 20 lo mezcla, 40 lo tapa; el click del slider cambia el valor y se guarda.

[31-12-2026 17:45] Version 1.5 (build .21):
- [x] Opacidad renombrado; control a la izquierda y valor al final de la barra.
- [x] Escaneo de ejecutables con hasta 5 hilos.
- [x] Ventana movable por el borde superior/laterales.
- [x] Botón ? con ayuda al hover.
- [x] Verificado: slider nuevo cambia y guarda (36), ayuda aparece al hover, arrastre mueve la ventana, 0/20/40 con patrón.
- [x] Reemplazar Opacity por Opacidad y moverlo al margen del inicio de la barra de control. Lo mismo que el nivel de opacidad (valor) que debería estar indentado a derecha, al final de la barra.
- [x] La indexación de ejecutables podría realizarse en múltiples hilos, para que demore menos (digamos unos 5 hilos, si es que ahora no esta haciendose de esa forma)
- [x] La ventana puede ser movible, o es muy complicado?
- [x] Podría incluirse un ícono en el rincón derecho inferior con un signo de pregunta al cual su uno se posa sobre él con el mouse se muestre una pequeña ventana de ayuda con los parámetros y combinaciones de teclas, a hodo de ayuda? El estilo, debería ser del mismo tipo de la ventana principal, con el mismo nivel de opacidad.
- [x] Debe guardar la última posición de la ventana. Las coordenadas deben guardarse en el archivo settings.txt.
- [x] Al hacer click en el cuadro de búsqueda, antes de comenzar a escribir una nueva búsqueda, debería limpiarse lo escrito anteriormente. Por ejemplo: Antes había buscado "note" al hacer click y comenzar a escribir visual ahora queda así "notevisual", así que debería borrarse "note" antes de escribir "visual" y mostrarse un cursor indicando donde se escribe. Implementado en build .25.
- [x] Puedes mostrar junto al mensaje "Buscando ejecutables... " el directorio que se está escaneando, para tener una idea de cuanto falta para que acabe la búsqueda? Si no es posible, mientras esté activa labúsqueda, puedes mostrar algún indicador en movimiento? Implementado en build .27: mientras escanea, el pie muestra puntos animados.
- [x] Luego de terminado el indexado, puedes poner una alerta de finalización del proceso con la cantidad de archivos indexados.
- [x] Junto al mensaje "Buscando ejecutables...  en lugar de los puntos en movimiento, puedes mostrar la cantidad de archivos indexados, ya que con ver crecer el número el usuario sabrá que el proceso esta en curso.