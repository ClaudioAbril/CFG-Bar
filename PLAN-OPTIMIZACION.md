# Plan de optimización — CFG-Bar

Fecha: 2027-01-01 · Estado actual: build `.37`, commit `2b032c0` (Version 1.50) · Alcance: **solo plan, sin cambios de código todavía**

## Resumen ejecutivo

El proyecto está funcional y el escaneo incremental ya existe (caché SQLite + comparación por tamaño/mtime). Los cuellos de botella reales están en tres sitios: **(1)** la búsqueda re-normaliza y re-puntúa cada app en cada tecla; **(2)** el escaneo paraleliza mal (un mutex global + `std::filesystem` por entrada) y duplica las entradas en memoria; **(3)** cada `Ctrl+R` vuelve a lanzar PowerShell y re-descubre todo. Ninguna mejora requiere rediseño: son cambios localizados con riesgo bajo/medio y medibles con `--diag`.

## Estado actual (evidencia)

- `src/main.cpp` (1.629 líneas), `src/apps.cpp` (621), `src/scan_cache.cpp` (206), `src/search.cpp` (90). Compilación: `build.bat` con `g++ -O2`, pero `sqlite3.c` se compila **sin `-O2`**.
- Escaneo: 5 hilos fijos, `DirectoryTracker` con `std::set<fs::path>` + mutex global (`apps.cpp:305-324`); recorrido con `std::filesystem::directory_iterator` (`apps.cpp:372`).
- Búsqueda: `searchApps` (`search.cpp:74-90`) llama a `score()` 1 vez por app en el filtro y **2 veces por comparación** en el `std::sort`; `score()` normaliza nombre/publisher/target/aliases desde cero en cada llamada.
- Caché: `saveDiskCache` hace `DROP TABLE` + re-inserta todo en cada escaneo completo (`scan_cache.cpp:158-196`).
- `discoverApps()` (`apps.cpp:601-621`) corre en cada `rebuildApps()`: Start Menu + registro + `config/apps.txt` + **PowerShell `Get-StartApps`** (`loadUwpApps`, `apps.cpp:542-599`).
- `handleScanDone` → `rebuildApps()` re-descubre todo tras el escaneo (`main.cpp:653-662`).
- `g_diskApps` y `g_apps` guardan copias duplicadas de las entradas de disco (`main.cpp:84,109` + `mergeApps`).
- `WM_MOVE` llama a `saveWindowPosition()` → reescribe `config/settings.txt` en cada píxel de arrastre (`main.cpp:1226-1234`, `193-197`).
- `WM_ERASEBKGND` llama a `BeginPaint`/`EndPaint` dentro del handler (uso incorrecto del HDC provisto, `main.cpp:1241-1249`).
- Código muerto: `looksLikeTextFile` (`apps.cpp:245-258`, nunca llamada), `scannedTitle` (`main.cpp:760-763`), `g_panelBrush` creado y nunca dibujado.
- `g_scanCancel` existe pero `scanDirectory` nunca lo consulta (`main.cpp:111,593` vs `apps.cpp:351-438`).

---

## Fase 0 — Quick wins (bajo riesgo, ~1 sesión)

| # | Cambio | Archivo | Impacto |
|---|--------|---------|---------|
| 0.1 | Compilar `sqlite3.c` con `-O2` (hoy sin optimización) | `build.bat:4` | Menos CPU en carga/guardado de caché |
| 0.2 | Eliminar código muerto: `looksLikeTextFile`, `scannedTitle`, `g_panelBrush` | `apps.cpp`, `main.cpp` | Mantenimiento |
| 0.3 | `WM_ERASEBKGND`: usar el `HDC` de `lParam`, sin `BeginPaint` | `main.cpp:1241` | Flicker / paint correcto |
| 0.4 | Debounce de `saveWindowPosition`: escribir solo al soltar el mouse (timer 300 ms tras último `WM_MOVE`) | `main.cpp:1226` | Evita reescribir `settings.txt` cientos de veces por arrastre |
| 0.5 | Guardado atómico de caché: escribir en `disk_scan.sqlite.tmp` y `MoveFileExW` al destino (hoy un corte a mitad de `DROP TABLE` destruye la caché) | `scan_cache.cpp:136` | Robustez sin costo |
| 0.6 | No copiar `disk_scan.sqlite` a `dist/` en el build (es caché local de runtime) | `build.bat:18` | Dist limpio |

**Verificación:** build OK + arranque normal + mover ventana (settings se escribe 1 vez) + `Ctrl+R` y verificar que la caché se regenera.

## Fase 1 — Búsqueda instantánea (alto impacto, riesgo bajo)

Problema: por tecla se normaliza ~4.000 entradas 3 veces (1 filtro + 2 por comparación de sort). El sort es O(n log n) → ~50.000 recomputaciones de `score()`.

1. **Índice normalizado precomputado** (`src/search.cpp`): al construir `g_apps`, cachear por app el `haystack` ya normalizado (minúsculas + sin acentos) y los campos normalizados. `score()` pasa a leer strings ya normalizados.
2. **Puntuar una sola vez**: `searchApps` devuelve `std::vector<std::pair<const AppEntry*, int>>`, puntúa en el filtro y ordena por el score guardado. El comparador deja de llamar a `score()`.
3. **Debounce opcional** (80–120 ms) en `WM_CHAR` → `refreshResults`: solo si la medición muestra lag; mantener respuesta inmediata a Enter/flechas. Decisión pendiente de UX (ver Preguntas abiertas).
4. `result.reserve(apps.size())` → reservar un tope (p. ej. 128) o usar vector sin reserva: con 50 resultados máximos no hace falta reservar 4.000 punteros por tecla.

**Verificación:** misma lista/orden que hoy para queries de prueba (`note`, `visual`, `whatsapp`, `+2+3`); medir ms de `searchApps` con `--diag` antes/después.

## Fase 2 — Escaneo sin fricción (alto impacto, riesgo medio)

1. **`DirectoryTracker` → `unordered_set<std::string>`** con clave canónica en string: eliminar `std::set<fs::path>` (árbol, comparaciones caras) y el mutex por directorio. Calcular `weakly_canonical` una sola vez por directorio y cachear el resultado; usar `std::atomic<size_t>` + `unordered_set` con mutex solo alrededor del `insert` (o sharding por worker).
2. **Cola de trabajo real**: hoy la asignación es por stride (`index += workerCount`) — un disco lento bloquea a su worker. Reemplazar por un índice atómico compartido (`nextTask`) para que los hilos tomen la siguiente tarea libre. Workers = `min(hardware_concurrency, tasks)` en vez de 5 fijos.
3. **Un `status()` por entrada**: hoy se llama `it->is_directory()` y luego `it->is_regular_file()` (2 syscalls por entrada). Usar `it->status()` una vez y derivar tipo + atributos. Evaluar `FindFirstFileExW`/`FindNextFileW` con `FIND_FIRST_EX_LARGE_FETCH` para directorios grandes (menos overhead que `std::filesystem`).
4. **Evitar allocs por archivo**: `path.wstring()` se llama 4–5 veces por ejecutable (id, target, path, lookup en `previous`). Extraer una vez. `hasExecutableExtension` ya re-extrae la extensión: reutilizar la calculada. `isExecutableFile` solo debe inspeccionar el nombre completo para `.com` (hoy `generic_wstring()` escanea el path entero en cada `.com`).
5. **Contadores thread-local**: `indexed`/`new`/`changed`/`unchanged` hacen `fetch_add` por archivo (~3,1 M de archivos). Acumular en variables locales por worker y volcar al final.
6. **Cancelación real**: consultar `g_scanCancel` en el bucle de `scanDirectory` para que `Ctrl+R` durante un escaneo lo detenga de verdad.

**Verificación:** mismo conteo `apps=3782`, `complete=1`, `indexed` igual que hoy; medir ms de escaneo completo y de escaneo con caché (debe ser igual de rápido: la caché no se usa para saltar el recorrido, solo para clasificar).

## Fase 3 — Caché delta + descubrimiento barato (medio impacto, riesgo medio)

1. **`saveDiskCache` incremental**: en vez de `DROP TABLE` + re-inserción total, usar los conteos ya calculados (nuevos/modificados/sin cambios): `INSERT` solo nuevos, `UPDATE` modificados, `DELETE` eliminados, en una transacción. Solo se guarda si `complete == true` (regla actual, se mantiene).
2. **Separar fuentes estáticas de disco**: cachear el resultado de `discoverApps()` (Start Menu + registro + config + UWP) con TTL (p. ej. 1 h) y solo fusionar `g_diskApps` en cada `rebuildApps`. Hoy `handleScanDone` re-lanza PowerShell tras cada escaneo.
3. **UWP sin PowerShell en caliente**: cachear la salida de `Get-StartApps` en `config/` (o en la propia caché SQLite) y refrescarla solo en `Ctrl+R` o por TTL. Alternativa futura: `IApplicationActivationManager` (sin proceso).
4. **Propiedad única de las entradas de disco**: hoy `g_diskApps` y `g_apps` duplican cada entrada (~2× memoria de strings). Mantener `g_diskApps` como fuente y fusionar por puntero/índice en `g_apps`, o mover (no copiar) al fusionar. `previousByPath` ya usa punteros — extender el patrón.

**Verificación:** `Ctrl+R` dos veces seguidas → segunda pasada clasifica todo como "sin cambios" y la caché queda idéntica; UWP sigue apareciendo tras arranque en frío.

## Fase 4 — Render y ventana (bajo impacto, riesgo bajo)

1. **Resize solo en `WM_SIZE`**: hoy `WM_PAINT` vuelve a hacer `g_rt->Resize` si difiere; eliminar la comprobación redundante (el `Resize` de `WM_SIZE` ya basta).
2. **Cachear `trim(g_query)`** por frame en `drawUI` (hoy se recalcula 3 veces: `showResultsArea`, `summaryOnly`, y en `desiredWindowHeight`).
3. **Caret sin `CreateTextLayout` por paint**: cachear el layout mientras `g_query` no cambie.
4. `ensureBrushes()` ya es O(1) tras la primera vez; sin cambios.

**Verificación:** visual (sin cambios) + `WM_PAINT` sin `Resize` duplicado en `--diag`.

## Fase 5 — Medición y tests (habilita todo lo anterior)

1. Contadores `--diag` de duración: `searchApps` ms, `discoverApps` ms, `saveDiskCache` ms, escaneo por worker.
2. Recrear `tests/` (hoy no existe en el repo) con harness de benchmark: `test_search` (ranking esperado para queries fijas), `test_incremental` (nuevo/modificado/sin cambios) y `test_cache_meta` (TTL, `complete=false` no sobrescribe). Los tests históricos se corrieron ad-hoc; hay que persistirlos.
3. Regla de oro: ninguna fase se cierra sin build + los 3 tests + verificación visual en Edge no aplica (es Win32) → prueba manual de arranque/`Ctrl+R`/búsqueda.

---

## Orden recomendado

**Fase 0 → 1 → 5 (medición) → 2 → 3 → 4.** La Fase 5 se adelanta a la 2 para medir antes de tocar el escaneo. Fases 0 y 1 son independientes y pueden ir en el mismo build.

## Riesgos

- **Ranking de búsqueda**: cambiar `searchApps` puede alterar el orden. Mitigación: tests de ranking con queries fijas antes de tocar.
- **Semántica de `complete`**: la cola de trabajo y los contadores thread-local no deben alterar el flag `complete` ni la regla "no guardar caché si el escaneo no terminó".
- **Delta de caché**: si el delta falla a mitad, la caché queda inconsistente. Mitigación: transacción + guardado atómico (Fase 0.5) + rollback.
- **UWP cacheado**: una app UWP nueva no aparecería hasta el TTL. Mitigación: refrescar en `Ctrl+R` (ya existe el flujo).

## Preguntas abiertas (decidir antes de implementar)

1. ¿Debounce de búsqueda (80–120 ms) o respuesta inmediata por tecla? (Recomendación: inmediato hasta medir; debounce solo si hay lag real.)
2. ¿Workers = `hardware_concurrency` o mantener tope de 5? (Recomendación: tope `min(hardware_concurrency, 8)`.)
3. ¿UWP: cachear PowerShell con TTL o migrar a `IApplicationActivationManager`? (Recomendación: cachear primero; la migración es fase posterior.)
4. ¿Cap de 20.000 entradas de disco se mantiene? (Recomendación: sí, hasta medir memoria real con `g_apps` único.)

## Fuera de alcance

- Cambiar el diseño visual, el formato de `config/apps.txt`, la calculadora o el sistema de hotkeys.
- Reemplazar Direct2D/SQLite por otras tecnologías.
