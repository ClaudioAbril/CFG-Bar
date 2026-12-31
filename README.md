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
+- En Windows 11 22621+ la ventana usa el backdrop acrílico de DWM (blur real); en versiones anteriores usa translucidez por capa.
- Solo una instancia: abrir CFG-Bar otra vez trae a la ventana que ya está abierta en lugar de crear otra.
- Escribir para buscar; flechas para navegar; Enter para abrir.
- Si la consulta empieza con `+`, se evalúa como calculadora (`+23+2`, `+23+2*3`, `+(1+2)*3`). Se admiten `+ - * /`, decimales y paréntesis; Enter copia el resultado al portapapeles. Si la expresión es inválida, se muestra un error.
- `Ctrl+Enter`: abrir como administrador (UAC).
- `Esc`: ocultar.
- `Ctrl+R`: recargar aplicaciones y volver a escanear ejecutables.
- `Ctrl+Alt+Q`: salir.
- Al iniciar, CFG-Bar escanea en segundo plano todas las unidades fijas y agrega a la lista los `.exe`, `.com`, `.bat` y `.ps1` que encuentra (grupo `Detectados`). Omite carpetas del sistema y cachés comunes para mantener la vista rápida. La lista se mantiene en memoria; no se modifica `config/apps.txt`.
- Casilla del pie: iniciar con Windows oculto.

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
# CFG-Bar
