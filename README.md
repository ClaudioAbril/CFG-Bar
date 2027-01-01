# CFG-Bar C++

CFG-Bar nativa en C++ para Windows: overlay de lanzamiento con búsqueda local y lanzamiento normal/administrador.

## Build

```bat
build.bat
```

Requiere MinGW-w64 con g++ 15 y las librerías de Direct2D/DirectWrite (incluidas en MinGW-w64). El resultado es `CFG-Bar.exe` y una copia lista en `dist\CFG-Bar.exe` con su `config\apps.txt`.

## Distribución

`dist\` contiene el ejecutable y la configuración. Ejecuta `dist\CFG-Bar.exe` desde esa carpeta para usar el archivo `config\apps.txt` incluido.

## Uso

- `Alt+Space`: mostrar/ocultar. Si esa combinación está ocupada, CFG-Bar usa `Ctrl+Alt+Space` o `Ctrl+Alt+Shift+Space` para abrir/focar la ventana.
- El fondo usa un panel de opacidad; no hay blur. El control está en la ventana de ayuda.
- Solo una instancia: abrir CFG-Bar otra vez trae a la ventana que ya está abierta en lugar de crear otra.
- Escribir para buscar; flechas para navegar; Enter para abrir.
- Si la consulta empieza con `+`, se evalúa como calculadora (`+23+2`, `+23+2*3`, `+(1+2)*3`). Se admiten `+ - * /`, decimales y paréntesis; Enter copia el resultado al portapapeles. Si la expresión es inválida, se muestra un error.
- `Ctrl+Enter`: abrir como administrador (UAC).
- `Esc`: ocultar.
- `Ctrl+R`: recargar aplicaciones y volver a escanear ejecutables.
- `Ctrl+Alt+Q`: salir.
- Opacidad: abrí **?** y arrastrá la barra **Opacidad** (0 a 40) o usá `Ctrl+Alt+←/→` (4 pasos); `Ctrl+Alt+0` resetea a 35. El valor se guarda en `config/settings.txt`.
- El botón **?** abre/oculta la ayuda por click; también se abre al pasar el mouse. La ayuda incluye la opacidad y la casilla **Iniciar con Windows**; la fila completa de la casilla es clicable.
- La ventana se mueve arrastrando el borde superior o los laterales.
- La última posición se guarda en `config/settings.txt` (`window_x`/`window_y`) y se restaura al abrir. Cambiar la opacidad conserva esas coordenadas.
- Al iniciar, CFG-Bar escanea en segundo plano todas las unidades fijas con hasta 5 hilos y agrega a la lista los `.exe`, `.com`, `.bat` y `.ps1` que encuentra (grupo `Detectados`). Los detectados se muestran como `nombre (ruta completa)` para distinguir archivos con el mismo nombre en distintas carpetas. Durante el escaneo, el pie del mensaje muestra la cantidad de archivos procesados. Omite carpetas del sistema y cachés comunes para mantener la vista rápida. También omite junctions/symlinks para no repetir carpetas. La lista se mantiene en memoria; no se modifica `config/apps.txt`.
- El resultado del escaneo de disco se cachea en la base de datos de escaneo (junto a la config), con tamaño y fecha de cada ejecutable. Si la caché tiene menos de 12 h, al iniciar no se vuelve a escanear; `Ctrl+R` hace un escaneo incremental: recorre las carpetas, compara cada ejecutable con la caché y distingue nuevos, modificados y sin cambios. El recorrido de carpetas sigue siendo necesario para detectar archivos nuevos o borrados, pero los ejecutables conocidos se clasifican sin tratarlos como procesados desde cero. Si el escaneo no termina completo, no reemplaza ni guarda la caché. Al terminar aparece una alerta con archivos vistos, nuevos, modificados, sin cambios, ejecutables y aplicaciones.
- Además agrega por defecto las apps UWP instaladas, usando su AUMID con `shell:AppsFolder` (grupo `Apps de Windows`). Las apps ya definidas en `config/apps.txt` no se duplican.

## Configuración

`config/apps.txt` permite agregar portables y scripts:

```text
# name | kind | target | command | args | admin | aliases | group
Mi app portable | portable | C:\Apps\miapp.exe | | | 0 | | Personalizadas
Mi script | script | C:\Scripts\script.ps1 | | | 0 | | Scripts
```

- `args` separado por `;`.
- `aliases` separado por comas.
- `1` en `admin` abre con UAC; `0` normal.

## Ajuste de opacidad

`config/settings.txt` contiene el nivel de opacidad de la ventana:

```text
opacidad=35
```

El rango es `0` (fondo claro) a `40` (opaco). También se puede ajustar desde la ventana de ayuda.
