# Lámparas Inspire (mando RF de 2,4 GHz)

Controla desde Home Assistant las lámparas Inspire de techo con temperatura de color que traen un
**mando blanco de 2,4 GHz** (10 botones: encender, apagar, brillo +/−, más fría, más cálida, ciclo
de brillo, ciclo de color, luz nocturna y apagado en 30 min). Un ESP32-C3 con un nRF24L01+ hace de
**puente de radio** para la integración de Home Assistant [Inspire RF](https://github.com/agustinamu/ha-inspire):
las lámparas se añaden desde la interfaz de HA, sin límite, y cada una es una **luz** con encendido,
brillo y temperatura de color. No hace falta abrir ni modificar la lámpara, y el mando original
sigue funcionando.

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

1. En el ESPHome Builder de Home Assistant, dispositivo nuevo y pega [`esphome.yaml`](esphome.yaml).
2. Primera instalación por USB; después, por WiFi.
3. En el log debe salir `nRF24 listo`. Si sale `El nRF24 no responde (SETUP_AW=00…)`: cableado o
   alimentación del adaptador.
4. Instala la integración [Inspire RF](https://github.com/agustinamu/ha-inspire) (HACS), elige este
   dispositivo como puente y añade las lámparas pulsando su mando. Cómo funciona y qué esperar, en su
   README.

No hace falta activar «Permitir que el dispositivo realice acciones de Home Assistant» en la
integración ESPHome: los eventos llegan sin él (probado el 5-dic-2026) y el puente no llama a
ninguna acción. Déjalo desactivado.

## Interfaz con Home Assistant

En inglés, porque la documenta la integración:

- Acción `esphome.<nodo>_inspire_send`: `remote` («A5 5A») y `commands` (lista de enteros, p. ej.
  `[111]` = on, `[102, 102]` = dos «brillo +»; ver Protocolo). Órdenes desconocidas o un mando mal
  escrito: no se envía nada (aviso en el log).
- Evento `esphome.inspire_received` por cada pulsación nueva de cualquier mando: `remote`,
  `command` (decimal, como texto) y `held` (`"true"` si es mantenida).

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

- Componente: [`components/inspire/`](../../components/inspire/) (radio del puente y driver nRF24).
  El estado supuesto de cada lámpara lo lleva la integración (`logic.py`).
- Tests del protocolo en el PC, con vectores de referencia:

  ```sh
  cd components/inspire/tests
  g++ -std=c++17 -I.. test_protocolo.cpp -o /tmp/tp && /tmp/tp < vectores.txt
  ```

- Compilación local: `esphome compile devices/inspire/test.yaml` (no se sube; usa el componente
  local y un ID de mando inventado). `base.yaml` lleva todo el dispositivo; `package.yaml` le añade
  el componente desde GitHub.
- Hasta diciembre de 2026 el ESP32 llevaba él mismo 4 lámparas fijas con su estado; se quitaron al
  pasar a la integración (están en el historial de git).
- El Builder guarda en caché el package y el componente por separado (`refresh: 1d`): tras un cambio,
  «Clean Build Files» para recompilar con lo último.
- `transmitir: "false"` (substitution) deja el ESP32 escuchando y escribiendo en el log lo que
  emitiría, sin emitir.

## Pendiente

- Medir el umbral para distinguir dos toques seguidos de los mandos sin contador (`SILENCIO_MS`).
