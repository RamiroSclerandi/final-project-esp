// Codec de ChirpStack v4 para AC-PB-CASI-TAB01: medidor de energia Phoenix EMpro.
// Es el par de src/codec/CompactBinaryCodec.cpp: si cambia el formato de uno, cambian los dos.
// Lo que devuelve decodeUplink es el "object" del uplink, que AURA publica como "values".
//
// SUBIDA, fPort 1, 42 bytes, big endian:
//   [0] version del formato (1)   [1..2] arranques   [3..4] secuencia
//   [5..8] hora Unix (0 = sin hora)   [9] lecturas perdidas
//   [10..11] mascara de validez: bit n = canal n de CANALES   [12..41] los canales, en orden
// Un canal invalido no aparece en values. Los datos del nodo ([1..9]) tampoco: values lleva
// solo mediciones (contrato v4.0, 3.1). El nodo no acepta comandos.

var FPORT_MEDICION = 1;
var VERSION = 1;
var LARGO = 42;
var INICIO_CANALES = 12;

// "divisor" pasa el entero recibido a la unidad que indica el nombre.
var CANALES = [
  { nombre: "tension_l1_v", bytes: 2, divisor: 10 },
  { nombre: "tension_l2_v", bytes: 2, divisor: 10 },
  { nombre: "tension_l3_v", bytes: 2, divisor: 10 },
  { nombre: "tension_l12_v", bytes: 2, divisor: 10 },
  { nombre: "tension_l23_v", bytes: 2, divisor: 10 },
  { nombre: "tension_l31_v", bytes: 2, divisor: 10 },
  { nombre: "corriente_l1_a", bytes: 3, divisor: 100 },
  { nombre: "corriente_l2_a", bytes: 3, divisor: 100 },
  { nombre: "corriente_l3_a", bytes: 3, divisor: 100 },
  { nombre: "frecuencia_hz", bytes: 2, divisor: 100 },
  { nombre: "potencia_activa_kw", bytes: 3, divisor: 1000, conSigno: true },
  { nombre: "energia_activa_kwh", bytes: 4, divisor: 100 }
];

function leerEntero(b, inicio, cantidad, conSigno) {
  // Con multiplicaciones: los operadores de bits de JavaScript dan negativo con 32 bits.
  var valor = 0;
  for (var i = 0; i < cantidad; i++) valor = valor * 256 + b[inicio + i];
  if (conSigno && b[inicio] >= 0x80) valor -= Math.pow(256, cantidad);
  return valor;
}

function decodeUplink(input) {
  var b = input.bytes;
  if (input.fPort !== FPORT_MEDICION) {
    return { errors: ["fPort " + input.fPort + " desconocido (1 = medicion)"] };
  }
  if (b.length !== LARGO) {
    return { errors: ["medicion: " + b.length + " bytes, se esperaban " + LARGO] };
  }
  if (b[0] !== VERSION) {
    return { errors: ["version de formato " + b[0] + " desconocida, se esperaba " + VERSION] };
  }
  var mascara = leerEntero(b, 10, 2, false);
  if ((mascara >> CANALES.length) !== 0) {
    return { errors: ["mascara de canales invalida 0x" + mascara.toString(16)] };
  }
  if (mascara === 0) {
    return { errors: ["ningun canal valido: el nodo no pudo leer el medidor"] };
  }

  var values = {};
  var warnings = [];
  var inicio = INICIO_CANALES;
  for (var n = 0; n < CANALES.length; n++) {
    var canal = CANALES[n];
    if (mascara & (1 << n)) {
      values[canal.nombre] = leerEntero(b, inicio, canal.bytes, canal.conSigno) / canal.divisor;
    } else {
      warnings.push(canal.nombre + ": sin lectura valida");
    }
    inicio += canal.bytes;
  }
  return { data: values, warnings: warnings };
}

// ChirpStack no define "module": solo existe cuando se prueba el codec con Node.
if (typeof module !== "undefined") {
  module.exports = { decodeUplink: decodeUplink };
}
