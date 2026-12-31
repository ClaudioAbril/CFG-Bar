# DEVELOPMENT_LOG

[31-12-2026 01:25] Pendientes para mañana (CFG-Bar, rama main, commit 3476ae5, build .15 en dist):
- [x] No hay transparencia de acrílico: el build .15 aplica el backdrop DWM (`backdrop acrylic ... set=0`), pero la ventana no se ve transparente. Revisar composición/DWM y validar visualmente.
- [x] Al realizar un cálculo matemático y pulsar ENTER no se guarda el resultado en el portapapeles. Reproducir: calcular, Enter, verificar clipboard.

[31-12-2026 14:20] Opacidad única (build .20):
- [x] Se reemplazó el control de blur por uno de opacidad (0-40): 0 fondo claro con UI, 20 ~50%, 40 opaco.
- [x] Se persistió en `config/settings.txt` como `opacity=20`.
- [x] Verificado con patrón: 0 deja ver el fondo, 20 lo mezcla, 40 lo tapa; el click del slider cambia el valor y se guarda.

- [] Reemplazar Opacity por Opacidad y moverlo al margen del inicio de la barra de control. Lo mismo que el nivel de opacidad (valor) que debería estar indentado a derecha, al final de la barra.
- [] La indexación de ejecutables podría realizarse en múltiples hilos, para que demore menos (digamos unos 5 hilos, si es que ahora no esta haciendose de esa forma)
- [] La ventana puede ser movible, o es muy complicado?
- [] Podría incluirse un ícono en el rincón derecho inferior con un signo de pregunta al cual su uno se posa sobre él con el mouse se muestre una pequeña ventana de ayuda con los parámetros y combinaciones de teclas, a hodo de ayuda? El estilo, debería ser del mismo tipo de la ventana principal, con el mismo nivel de opacidad.

