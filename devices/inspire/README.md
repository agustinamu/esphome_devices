# Lámparas Inspire (mando RF de 2,4 GHz)

Controla desde Home Assistant las lámparas Inspire de techo con temperatura de color que traen un
**mando blanco de 2,4 GHz** (10 botones: encender, apagar, brillo +/−, más fría, más cálida, ciclo
de brillo, ciclo de color, luz nocturna y apagado en 30 min). Un ESP32-C3 con un nRF24L01+ hace de
mando: cada lámpara aparece en HA como una **luz** con encendido, brillo y temperatura de color.
No hace falta abrir ni modificar la lámpara, y el mando original sigue funcionando.

Probado con un modelo de mando (chip PL51WT020) y tres lámparas. Que todos los mandos de este tipo
usen la misma dirección de radio es una suposición: si el tuyo no aparece al emparejar, no es compatible.

## Material

- ESP32-C3 SuperMini.
- nRF24L01+ con amplificador (PA+LNA y antena SMA) y su adaptador con regulador (HW-200 o similar).
- 7 cables cortos (26 AWG).

| Adaptador nRF24 | C3 con cables (por defecto) | C3 soldado sobre la tira del adaptador |
|-----------------|-----------------------------|----------------------------------------|
| VCC | 5V | 5V (cable) |
| GND | GND | GND (cable) |
| SCK | GPIO4 | GPIO2 |
| MISO | GPIO5 | GPIO0 |
| MOSI | GPIO6 | GPIO1 |
| CSN | GPIO7 | GPIO3 |
| CE | GPIO10 | GPIO4 |
| IRQ | sin conectar | cortado |

VCC va a 5V: el regulador del adaptador da los 3,3 V, porque el del C3 no aguanta los picos del amplificador.
Suelda siguiendo la serigrafía, no la posición de los pines: el orden cambia entre lotes. Con otro
cableado, pon los pines en el stub:

```yaml
substitutions:
  pin_sck: GPIO2
  pin_miso: GPIO0
  pin_mosi: GPIO1
  pin_csn: GPIO3
  pin_ce: GPIO4
```

Con el C3 soldado sobre la tira, ESPHome avisa de que GPIO2 es un pin de arranque: es normal (el
nRF24 no lo fuerza al arrancar).

Antes de montar nada encima, comprueba con el multímetro que cada pin de la tira del adaptador
tiene continuidad con su patilla del módulo nRF24: una pista rota deja el nRF24 sin contestar.

## Instalación

1. En el ESPHome Builder de Home Assistant, dispositivo nuevo y pega [`esphome.yaml`](esphome.yaml)
   (ajusta los nombres si quieres).
2. Primera instalación por USB; después, por WiFi.
3. En el log debe salir `nRF24 listo`. Si sale `El nRF24 no responde (SETUP_AW=00…)`: cableado o
   alimentación del adaptador.

## Añadir una lámpara

Hay 4 ranuras (Lámpara 1 a 4). Para cada lámpara:

1. En la página del dispositivo, pulsa **«Lámpara N emparejar»**.
2. En 30 s, pulsa cualquier botón del mando de esa lámpara. El sensor **«Último mando oído»** dice
   `Emparejado con el mando A5 5A` y el texto «Lámpara N mando» se rellena solo.
3. Renombra la luz en HA («Salón», etc.). Las ranuras que no uses se pueden ocultar.

El ID se guarda en el ESP32. También se puede escribir a mano en «Lámpara N mando» (dos bytes en
hexadecimal, como `A5 5A`). Para varias lámparas a la vez, crea un grupo de luces en HA.

## Cómo funciona y qué esperar

- **La lámpara no dice cómo está y el mando solo manda pasos** («un poco más de brillo»). El ESP32
  lleva la cuenta: 8 pasos de brillo y 10 de temperatura de color. Mover el brillo de 3 a 6 son tres
  pulsaciones de «brillo +»; ir al mínimo o al máximo pulsa un par de veces de más para corregir
  cualquier desajuste.
- **Escucha el mando original**: si alguien lo usa, la luz de HA se actualiza (encender, apagar,
  pasos sueltos y luz nocturna). Los botones de ciclo o mantener pulsado dejan el valor «incierto»:
  el siguiente cambio desde HA lleva antes la lámpara al tope y cuenta desde ahí.
- **Luz nocturna** (la luna del mando): más tenue que el brillo mínimo y lo más cálida. En HA es el
  brillo por debajo del 6 %: la luz la muestra al 2 % y bajar el brillo a ese tramo la activa. Con
  la lámpara apagada la luna no hace nada; desde ella, «brillo +» va al paso mínimo.
- **Tras arrancar el ESP32** el estado también es incierto: el primer cambio de brillo o color tarda
  un poco más (satura).
- Cada pulsación tarda ~0,5 s; la primera tras un rato sin usarla, algo más (la lámpara, en reposo,
  necesita una emisión más larga para oírla).
- Botones extra por lámpara: **luz nocturna** y **apagar en 30 min** (si no lo usas, desactívalo en HA).
- Sensor **«Último mando oído»**: cada pulsación de un mando Inspire cercano, con su ID.

## Puente para la integración de HA

[`puente.yaml`](puente.yaml) convierte el ESP32 en un puente para la integración
[Inspire RF](https://github.com/agustinamu/ha-inspire): las lámparas se añaden desde la interfaz de HA,
sin ranuras ni límite. Convive con las ranuras. En el stub:

```yaml
    files: [devices/inspire/package.yaml, devices/inspire/puente.yaml]
```

- Acción `esphome.<nodo>_inspire_send`: `remote` («A5 5A») y `commands` (lista de enteros, p. ej.
  `[111]` = on, `[102, 102]` = dos «brillo +»; ver Protocolo).
- Evento `esphome.inspire_received` por cada pulsación nueva: `remote`, `command` (decimal) y `held`.
  Llega sin activar «Permitir que el dispositivo realice acciones de Home Assistant» en la
  integración ESPHome: déjalo desactivado (probado el 5-dic-2026), el puente no llama a ninguna acción.

## Protocolo

Radio GFSK a 1 Mbps, canales 2474/2450/2426 MHz (nRF24 74/50/26), dirección `46 21 79 BD AA`, sin
CRC del nRF24. Tras la dirección, 104 bits:

```
10000 | 10 bytes, cada uno LSB primero | CRC-16 | 000
        [orden][00][05][ID 4B][contador][grupo][suma]
```

- Órdenes: off 60, apagar en 30 min 61, luz nocturna 62, ciclo brillo 63, ciclo color 64,
  brillo − 65, brillo + 66, más cálida 69, más fría 6A, on 6F. Ninguna es absoluta.
- ID: 2 bytes propios del mando + `DF 00` (pulsación corta) o `DF 80` (mantenida, una trama nueva
  cada 200 ms con el contador +1).
- Suma: bytes 0 a 7, módulo 256 (el grupo no entra). La lámpara ignora el byte de grupo.
- CRC-16/CCITT (polinomio 0x1021, MSB primero, init 0xFFFF, xorout 0xB7E3) sobre los 40 bits de la
  dirección y los 85 bits anteriores al CRC.
- La lámpara ignora una trama idéntica a la última que recibió; no exige contador creciente.
- El mando repite cada pulsación ~200 ms en cada canal. La lámpara no emite nada.

Implementación en C++ sin dependencias: [`components/inspire/inspire_protocolo.h`](../../components/inspire/inspire_protocolo.h).

## Desarrollo

- Componente: [`components/inspire/`](../../components/inspire/) (hub de radio, luz, driver nRF24).
- Tests en el PC (protocolo con vectores de referencia y lógica de estado):

  ```sh
  cd components/inspire/tests
  g++ -std=c++17 -I.. test_protocolo.cpp -o /tmp/tp && /tmp/tp < vectores.txt
  g++ -std=c++17 -I.. test_estado.cpp -o /tmp/te && /tmp/te
  ```

- Compilación local: `esphome compile devices/inspire/test.yaml` (no se sube; usa el componente
  local y un ID de mando inventado). `base.yaml` lleva todo el dispositivo; `package.yaml` le añade
  el componente desde GitHub.
- El Builder guarda en caché el package y el componente por separado (`refresh: 1d`): tras un cambio,
  «Clean Build Files» para recompilar con lo último.
- `transmitir: "false"` (substitution) deja el ESP32 escuchando y escribiendo en el log lo que
  emitiría, sin emitir.

## Pendiente

- Prueba con las lámparas: contar los pasos reales de brillo y color, medir cuánto se desajusta el
  estado supuesto y el umbral para distinguir dos toques seguidos de los mandos sin contador
  (`SILENCIO_MS`).
