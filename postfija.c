
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#define MAX 1024
#define MAX_TOKENS 512
#define MAX_TOKEN 64
#define MAX_RESULTADO 4096

#define OPERANDO 1
#define OPERADOR 2
#define PARENTESIS_ABRE 3
#define PARENTESIS_CIERRA 4

// Guarda cada elemento de la expresion.
typedef struct {
    char texto[MAX_TOKEN];
    int tipo;
} Token;

// Pila de operadores.
Token Pila[MAX_TOKENS];
int Tope = 0;

/* Recibe como parametro c, el cual es un caracter que representa
 * un operador matematico.
 * Identifica la precedencia de los operadores utilizados en las
 * expresiones matematicas (^, *, /, +, -).
 * Retorna un numero entero que representa la prioridad:
 * 3 para potencia, 2 para multiplicacion y division,
 * 1 para suma y resta, y 0 si no corresponde a ninguno.
 */
int prioridad(char c) {
    if (c == '^')
        return 3;
    else if (c == '*' || c == '/')
        return 2;
    else if (c == '+' || c == '-')
        return 1;
    else
        return 0;
}

/* Recibe como parametro c, el cual es un caracter.
 * Comprueba si el caracter recibido corresponde a alguno de los
 * operadores matematicos permitidos (+, -, *, /, ^).
 * Retorna 1 si el caracter es un operador y 0 en caso contrario.
 */
int es_operador(char c) {
    return c == '+' || c == '-' ||
           c == '*' || c == '/' || c == '^';
}

/* Recibe como parametros una cadena que contiene la expresion
 * matematica, un arreglo donde se almacenaran los tokens y un
 * apuntador para guardar la cantidad de elementos encontrados.
 * Analiza la expresion caracter por caracter, identificando y
 * clasificando operandos, operadores y parentesis.
 * Tambien verifica que los caracteres sean validos y que los
 * operandos y numeros decimales tengan un formato permitido.
 * Retorna 1 si el analisis se realiza correctamente y 0 si
 * encuentra algun error durante el proceso.
 */
int analizar_expresion(const char expresion[],
                       Token tokens[], int *cantidad) {
    int i = 0;
    int n = 0;

    while (expresion[i] != '\0') {
        unsigned char c = (unsigned char) expresion[i];

        // Ignorar espacios.
        if (isspace(c)) {
            i++;
            continue;
        }

        if (n >= MAX_TOKENS) {
            printf("Error: demasiados elementos en la expresion.\n");
            return 0;
        }

        // Leer parentesis.
        if (expresion[i] == '(' || expresion[i] == ')') {
            tokens[n].texto[0] = expresion[i];
            tokens[n].texto[1] = '\0';

            if (expresion[i] == '(')
                tokens[n].tipo = PARENTESIS_ABRE;
            else
                tokens[n].tipo = PARENTESIS_CIERRA;

            n++;
            i++;
        }

        // Leer operadores.
        else if (es_operador(expresion[i])) {
            tokens[n].texto[0] = expresion[i];
            tokens[n].texto[1] = '\0';
            tokens[n].tipo = OPERADOR;

            n++;
            i++;
        }

        // Leer numeros y variables.
        else if (isalnum(c) || expresion[i] == '_' ||
                 (expresion[i] == '.' &&
                  isdigit((unsigned char) expresion[i + 1]))) {
            int j = 0;
            int tiene_punto = 0;

            while (isalnum((unsigned char) expresion[i]) ||
                   expresion[i] == '_' ||
                   (expresion[i] == '.' &&
                    isdigit((unsigned char) expresion[i + 1]))) {

                // Validar decimal.
                if (expresion[i] == '.') {
                    if (tiene_punto) {
                        printf("Error: numero decimal incorrecto.\n");
                        return 0;
                    }
                    tiene_punto = 1;
                }

                // Revisar longitud.
                if (j >= MAX_TOKEN - 1) {
                    printf("Error: operando demasiado largo.\n");
                    return 0;
                }

                tokens[n].texto[j++] = expresion[i++];
            }

            tokens[n].texto[j] = '\0';
            tokens[n].tipo = OPERANDO;
            n++;
        }

        // Caracter no valido.
        else {
            printf("Error: caracter no permitido: %c\n",
                   expresion[i]);
            return 0;
        }
    }

    *cantidad = n;
    return 1;
}

/* Recibe como parametros un arreglo de tokens que contiene
 * los elementos de la expresion infija, un numero entero que
 * representa la cantidad de elementos y una cadena donde se
 * almacenara el resultado de la conversion.
 * Convierte una expresion de notacion infija a notacion postfija
 * utilizando una pila para organizar los operadores.
 * Recorre los elementos de izquierda a derecha, considerando
 * la prioridad y asociatividad de los operadores matematicos.
 * Retorna 1 si la conversion se realiza correctamente y 0
 * si encuentra errores, como parentesis desbalanceados.
 */
int CONV_POSTFIJA(Token entrada[], int cantidad,
                  char ExpPOS[]) {
    int n_salida = 0;
    int i;

    Tope = 0;
    ExpPOS[0] = '\0';

    // Recorrer la expresion de izquierda a derecha.
    for (i = 0; i < cantidad; i++) {

        // Agregar operandos directamente al resultado.
        if (entrada[i].tipo == OPERANDO) {
            if (n_salida >= MAX_TOKENS) {
                printf("Error: demasiados elementos en el resultado.\n");
                return 0;
            }

            strcat(ExpPOS, n_salida > 0 ? " " : "");
            strcat(ExpPOS, entrada[i].texto);
            n_salida++;
        }

        // Guardar parentesis izquierdo en la pila.
        else if (entrada[i].tipo == PARENTESIS_ABRE) {
            Pila[Tope++] = entrada[i];
        }

        // Resolver parentesis derecho.
        else if (entrada[i].tipo == PARENTESIS_CIERRA) {

            while (Tope > 0 &&
                   Pila[Tope - 1].tipo != PARENTESIS_ABRE) {

                if (n_salida >= MAX_TOKENS) {
                    printf("Error: demasiados elementos en el resultado.\n");
                    return 0;
                }

                strcat(ExpPOS, n_salida > 0 ? " " : "");
                strcat(ExpPOS, Pila[--Tope].texto);
                n_salida++;
            }

            // Verificar que exista un parentesis izquierdo.
            if (Tope == 0) {
                printf("Error: parentesis desbalanceados.\n");
                return 0;
            }

            // Eliminar el parentesis izquierdo sin agregarlo al resultado.
            Tope--;
        }

        // Procesar operadores matematicos.
        else if (entrada[i].tipo == OPERADOR) {

            while (Tope > 0 &&
                   Pila[Tope - 1].tipo == OPERADOR &&
                   (prioridad(Pila[Tope - 1].texto[0]) >
                    prioridad(entrada[i].texto[0]) ||
                    (prioridad(Pila[Tope - 1].texto[0]) ==
                     prioridad(entrada[i].texto[0]) &&
                     entrada[i].texto[0] != '^'))) {

                if (n_salida >= MAX_TOKENS) {
                    printf("Error: demasiados elementos en el resultado.\n");
                    return 0;
                }

                strcat(ExpPOS, n_salida > 0 ? " " : "");
                strcat(ExpPOS, Pila[--Tope].texto);
                n_salida++;
            }

            // Guardar el operador actual en la pila.
            Pila[Tope++] = entrada[i];
        }
    }

    // Vaciar los operadores restantes de la pila.
    while (Tope > 0) {

        // Verificar que no queden parentesis sin cerrar.
        if (Pila[Tope - 1].tipo != OPERADOR) {
            printf("Error: parentesis desbalanceados.\n");
            return 0;
        }

        if (n_salida >= MAX_TOKENS) {
            printf("Error: demasiados elementos en el resultado.\n");
            return 0;
        }

        strcat(ExpPOS, n_salida > 0 ? " " : "");
        strcat(ExpPOS, Pila[--Tope].texto);
        n_salida++;
    }

    return 1;
}

/* Es la funcion principal del programa y no recibe parametros.
 * Solicita al usuario el nombre de un archivo de texto que
 * contiene las expresiones matematicas que se desean convertir.
 * Abre el archivo, lee las expresiones linea por linea y utiliza
 * las funciones de analisis y conversion para procesarlas.
 * Finalmente, muestra las expresiones originales y sus resultados
 * en notacion postfija, y cierra el archivo al terminar.
 * Retorna 0 si el programa finaliza correctamente y 1 si ocurre
 * algun error que impide su ejecucion.
 */
int main(void) {
    FILE *archivo;
    char nombre_archivo[MAX];
    char ExpINF[MAX];
    char ExpPOS[MAX_RESULTADO];
    Token tokens[MAX_TOKENS];
    int cantidad;
    int numero_linea = 0;

    // Pedir el archivo.
    printf("Dame el nombre del archivo que deseas leer: ");

    if (fgets(nombre_archivo, sizeof(nombre_archivo), stdin) == NULL)
        return 1;

    nombre_archivo[strcspn(nombre_archivo, "\r\n")] = '\0';

    if (nombre_archivo[0] == '\0') {
        printf("Error: no se introdujo un nombre de archivo.\n");
        return 1;
    }

    // Abrir archivo.
    archivo = fopen(nombre_archivo, "r");

    if (archivo == NULL) {
        printf("Error: no se pudo abrir el archivo '%s'.\n",
               nombre_archivo);
        printf("Verifica el nombre y la ubicacion del archivo.\n");
        return 1;
    }

    printf("\nCONVERSION DE INFIJA A POSTFIJA\n");
    printf("Archivo: %s\n", nombre_archivo);
    printf("====================================\n");

    // Leer expresiones del archivo.
    while (fgets(ExpINF, sizeof(ExpINF), archivo) != NULL) {
        numero_linea++;

        ExpINF[strcspn(ExpINF, "\r\n")] = '\0';

        // Saltar lineas vacias.
        if (ExpINF[strspn(ExpINF, " \t\r\n")] == '\0')
            continue;

        printf("\nLinea %d\n", numero_linea);
        printf("Infija:   %s\n", ExpINF);

        if (!analizar_expresion(ExpINF, tokens, &cantidad))
            continue;

        if (cantidad == 0) {
            printf("Error: expresion vacia.\n");
            continue;
        }

        // Mostrar la conversion.
        if (CONV_POSTFIJA(tokens, cantidad, ExpPOS)) {
            printf("Postfija: %s\n", ExpPOS);
        } else {
            printf("No se pudo realizar la conversion.\n");
        }
    }

    // Cerrar archivo.
    fclose(archivo);

    printf("\n====================================\n");
    printf("Lectura del archivo finalizada.\n");

    return 0;
}

