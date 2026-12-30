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

- `Alt+Space`: mostrar/ocultar.
- Escribir para buscar; flechas para navegar; Enter para abrir.
- `Ctrl+Enter`: abrir como administrador (UAC).
- `Esc`: ocultar.
- `Ctrl+R`: recargar aplicaciones.
- `Ctrl+Alt+Q`: salir.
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
