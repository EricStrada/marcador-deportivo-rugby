
/**
 * @file SegmentDisplay.h
 * @brief Dos displays de 4 dígitos de 7 segmentos multiplexados mediante
 *        módulos con registros 74HC595 conectados en cascada.
 *
 * La clase proporciona la interfaz utilizada por Controller.cpp.
 * El refresco de los dígitos se realiza automáticamente mediante una
 * tarea independiente y un temporizador de 1 ms.
 *
 * Los textos admiten hasta 4 glifos; un '.' se une como punto decimal
 * al glifo anterior. Se alinean a la derecha.
 *
 * Los números se muestran sin ceros a la izquierda, utilizando
 * espacios vacíos.
 *
 * Índice de display:
 *   0 = LOCAL
 *   1 = VISITANTE
 */

 #pragma once

 #include <stdint.h>
 
 class SegmentDisplay {
 public:
     // Inicializa SPI y el refresco automático.
     void begin();
 
     // Escribe texto en uno de los displays.
     void setText(uint8_t display, const char* text);
 
     // Escribe un número sin ceros a la izquierda.
     void setNumber(uint8_t display, int value);
 
     // Activa o desactiva el punto decimal de las unidades.
     void setUnitsDot(uint8_t display, bool on);
 
     // Activa o desactiva el parpadeo de un display.
     void setBlink(uint8_t display, bool on);
 
     // Actualiza la temporización del parpadeo.
     // El refresco de los dígitos es independiente.
     void loop(uint32_t now);
 
 private:
     // Actualiza las máscaras de segmentos de un display.
     // Los cuatro dígitos se proporcionan de izquierda a derecha.
     void writeMasks(uint8_t display, const uint8_t masks[4]);
 };
 