
#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_NOMBRE          512
#define MAX_LINEA           8192
#define MAX_DIAGNOSTICOS    2000
#define MAX_CATEGORIA       48
#define MAX_DESCRIPCION     512
#define MAX_PILA            8192

typedef enum {
    ERROR,
    ADVERTENCIA
} Severidad;

typedef struct {
    int linea;
    int columna;
    Severidad severidad;
    char categoria[MAX_CATEGORIA];
    char descripcion[MAX_DESCRIPCION];
} Diagnostico;

typedef struct {
    char simbolo;
    int linea;
    int columna;
} Delimitador;

/* Almacena los diagnosticos generados por las revisiones propias. */
static Diagnostico diagnosticos[MAX_DIAGNOSTICOS];
static int total_diagnosticos = 0;

/* Pila utilizada para comprobar que los delimitadores esten correctamente cerrados. */
static Delimitador pila[MAX_PILA];
static int cima = -1;

/* Variables que conservan el estado de los comentarios entre lineas. */
static int dentro_comentario_bloque = 0;
static int dentro_comentario_token = 0;

/* Indica si el siguiente elemento de una directiva es un archivo de cabecera. */
static int espera_cabecera = 0;

/* Contadores generales de los tokens encontrados. */
static long long total_tokens = 0;
static long long tokens_reservadas = 0;
static long long tokens_identificadores = 0;
static long long tokens_numeros = 0;
static long long tokens_cadenas = 0;
static long long tokens_caracteres = 0;
static long long tokens_operadores = 0;
static long long tokens_delimitadores = 0;
static long long tokens_separadores = 0;
static long long tokens_preprocesador = 0;
static long long tokens_cabeceras = 0;
static long long tokens_desconocidos = 0;

/* Resultados independientes de la revision realizada con GCC. */
static int gcc_correcto = 0;
static int gcc_errores = 0;
static int gcc_advertencias = 0;

/* Palabras reservadas del lenguaje C11. */
static const char *palabras_reservadas[] = {
    "auto", "break", "case", "char", "const", "continue",
    "default", "do", "double", "else", "enum", "extern",
    "float", "for", "goto", "if", "inline", "int", "long",
    "register", "restrict", "return", "short", "signed",
    "sizeof", "static", "struct", "switch", "typedef",
    "union", "unsigned", "void", "volatile", "while",
    "_Alignas", "_Alignof", "_Atomic", "_Bool", "_Complex",
    "_Generic", "_Imaginary", "_Noreturn", "_Static_assert",
    "_Thread_local"
};

/* Operadores ordenados para reconocer primero los de mayor longitud. */
static const char *operadores[] = {
    ">>=", "<<=", "...", "->", "++", "--", "&&", "||",
    "<=", ">=", "==", "!=", "+=", "-=", "*=", "/=",
    "%=", "&=", "|=", "^=", "<<", ">>", "##"
};

/*
 * Recibe la posicion de una nueva incidencia, su severidad, una categoria
 * y una descripcion.
 * Guarda el diagnostico en el arreglo global para mostrarlo posteriormente.
 * No retorna ningun valor.
 */
static void registrar_diagnostico(
    int linea, int columna, Severidad severidad,
    const char *categoria, const char *descripcion
) {
    if (total_diagnosticos >= MAX_DIAGNOSTICOS) {
        return;
    }

    Diagnostico *d = &diagnosticos[total_diagnosticos++];

    d->linea = linea;
    d->columna = columna;
    d->severidad = severidad;

    snprintf(d->categoria, MAX_CATEGORIA, "%s", categoria);
    snprintf(d->descripcion, MAX_DESCRIPCION, "%s", descripcion);
}

/*
 * Recibe una cadena de texto que representa una linea del archivo.
 * Recorre sus caracteres para comprobar si contiene algun elemento
 * diferente de espacios, tabulaciones u otros espacios en blanco.
 * Retorna 1 si la linea esta vacia y 0 si contiene texto.
 */
static int es_linea_vacia(const char *texto) {
    while (*texto != '\0') {
        if (!isspace((unsigned char)*texto)) {
            return 0;
        }
        texto++;
    }

    return 1;
}

/*
 * Recibe una linea de texto.
 * Cuenta los caracteres que contiene sin incluir el salto de linea.
 * Retorna un numero entero con la longitud de la linea.
 */
static int contar_caracteres_linea(const char *texto) {
    int contador = 0;

    while (texto[contador] != '\0' && texto[contador] != '\n') {
        contador++;
    }

    return contador;
}

/*
 * Recibe una linea de texto y dos contadores por referencia.
 * Recorre la linea para contar los espacios normales y las tabulaciones.
 * Los resultados se almacenan directamente en los contadores recibidos.
 * No retorna ningun valor.
 */
static void contar_espacios_y_tabulaciones(
    const char *texto, long long *total_espacios, long long *total_tab
) {
    for (int i = 0; texto[i] != '\0'; i++) {
        if (texto[i] == ' ') {
            (*total_espacios)++;
        } else if (texto[i] == '\t') {
            (*total_tab)++;
        }
    }
}

/*
 * Recibe una linea de texto y una variable que conserva el estado
 * de los comentarios de bloque.
 * Identifica comentarios de una linea y comentarios de bloque, evitando
 * confundirlos con caracteres que aparecen dentro de cadenas o literales.
 * Actualiza el estado del comentario de bloque y retorna 1 si la linea
 * contiene algun comentario o 0 si no contiene ninguno.
 */
static int analizar_comentarios(const char *texto, int *dentro_bloque) {
    int encontro_comentario = 0;
    int dentro_cadena = 0;
    int dentro_caracter = 0;
    int escape = 0;

    for (int i = 0; texto[i] != '\0'; i++) {
        char actual = texto[i];
        char siguiente = texto[i + 1];

        if (*dentro_bloque) {
            encontro_comentario = 1;

            if (actual == '*' && siguiente == '/') {
                *dentro_bloque = 0;
                i++;
            }

            continue;
        }

        if (escape) {
            escape = 0;
            continue;
        }

        if ((dentro_cadena || dentro_caracter) && actual == '\\') {
            escape = 1;
            continue;
        }

        if (!dentro_caracter && actual == '"') {
            dentro_cadena = !dentro_cadena;
            continue;
        }

        if (!dentro_cadena && actual == '\'') {
            dentro_caracter = !dentro_caracter;
            continue;
        }

        if (dentro_cadena || dentro_caracter) {
            continue;
        }

        if (actual == '/' && siguiente == '/') {
            encontro_comentario = 1;
            break;
        }

        if (actual == '/' && siguiente == '*') {
            encontro_comentario = 1;
            *dentro_bloque = 1;
            i++;
        }
    }

    return encontro_comentario;
}

/*
 * Recibe un fragmento de texto y su longitud.
 * Compara el fragmento con la lista de palabras reservadas de C11.
 * Retorna 1 si encuentra una coincidencia exacta y 0 si no la encuentra.
 */
static int es_palabra_reservada(const char *texto, int longitud) {
    size_t cantidad = sizeof(palabras_reservadas) /
                      sizeof(palabras_reservadas[0]);

    for (size_t i = 0; i < cantidad; i++) {
        if ((int)strlen(palabras_reservadas[i]) == longitud &&
            strncmp(texto, palabras_reservadas[i],
                    (size_t)longitud) == 0) {
            return 1;
        }
    }

    return 0;
}

/*
 * Recibe el tipo de token, su contenido, su longitud y su posicion
 * dentro del archivo.
 * Muestra el token en forma de tabla y aumenta el contador general.
 * No retorna ningun valor.
 */
static void mostrar_token(
    const char *tipo, const char *texto, int longitud,
    int linea, int columna
) {
    printf("%-18s | %-24.*s | %5d | %5d\n",
           tipo, longitud, texto, linea, columna);

    total_tokens++;
}

/*
 * Recibe la posicion actual de una expresion dentro de una linea.
 * Busca coincidencias con los operadores compuestos y reconoce tambien
 * los operadores individuales del lenguaje C.
 * Retorna la cantidad de caracteres que ocupa el operador encontrado
 * o 0 si el caracter no corresponde a un operador.
 */
static int longitud_operador(const char *texto) {
    size_t cantidad = sizeof(operadores) / sizeof(operadores[0]);

    for (size_t i = 0; i < cantidad; i++) {
        int longitud = (int)strlen(operadores[i]);

        if (strncmp(texto, operadores[i], (size_t)longitud) == 0) {
            return longitud;
        }
    }

    if (strchr("+-*/%=<>!&|^~?:#", texto[0]) != NULL) {
        return 1;
    }

    return 0;
}

/*
 * Recibe una posicion de texto que puede contener un literal de cadena
 * o caracter.
 * Comprueba si antes de las comillas existe un prefijo valido de C,
 * como L, u, U o u8.
 * Retorna la longitud del prefijo o 0 cuando no existe.
 */
static int longitud_prefijo_literal(const char *texto) {
    if (texto[0] == 'u' && texto[1] == '8' &&
        (texto[2] == '"' || texto[2] == '\'')) {
        return 2;
    }

    if ((texto[0] == 'L' || texto[0] == 'u' || texto[0] == 'U') &&
        (texto[1] == '"' || texto[1] == '\'')) {
        return 1;
    }

    return 0;
}

/*
 * Recibe una posicion de texto que contiene un numero.
 * Utiliza strtod para reconocer numeros decimales, hexadecimales
 * y literales de punto flotante, incluyendo exponentes.
 * Despues reconoce los sufijos habituales de los literales numericos.
 * Retorna la longitud total del numero encontrado.
 */
static int longitud_numero(const char *texto) {
    char *final_numero;
    strtod(texto, &final_numero);

    if (final_numero == texto) {
        return 0;
    }

    int longitud = (int)(final_numero - texto);

    while (texto[longitud] == 'u' || texto[longitud] == 'U' ||
           texto[longitud] == 'l' || texto[longitud] == 'L' ||
           texto[longitud] == 'f' || texto[longitud] == 'F') {
        longitud++;
    }

    return longitud;
}

/*
 * Recibe una linea de codigo y su numero de linea.
 * Recorre el contenido para identificar y clasificar los tokens:
 * palabras reservadas, identificadores, numeros, cadenas, caracteres,
 * operadores, delimitadores, separadores, cabeceras y directivas.
 * Muestra cada token con su posicion y actualiza los contadores.
 * No retorna ningun valor.
 */
static void tokenizar_linea(const char *texto, int numero_linea) {
    int i = 0;

    while (texto[i] != '\0' && texto[i] != '\n') {
        int inicio = i;
        int longitud = 0;
        int prefijo = 0;

        if (dentro_comentario_token) {
            if (texto[i] == '*' && texto[i + 1] == '/') {
                dentro_comentario_token = 0;
                i += 2;
            } else {
                i++;
            }

            continue;
        }

        if (isspace((unsigned char)texto[i])) {
            i++;
            continue;
        }

        if (texto[i] == '/' && texto[i + 1] == '/') {
            break;
        }

        if (texto[i] == '/' && texto[i + 1] == '*') {
            dentro_comentario_token = 1;
            i += 2;
            continue;
        }

        /*
         * Reconoce una directiva del preprocesador.
         * Tambien permite espacios entre el simbolo # y su nombre.
         */
        if (texto[i] == '#') {
            int posicion_nombre = i + 1;

            while (texto[posicion_nombre] == ' ' ||
                   texto[posicion_nombre] == '\t') {
                posicion_nombre++;
            }

            i = posicion_nombre;

            while (isalnum((unsigned char)texto[i]) ||
                   texto[i] == '_') {
                i++;
            }

            longitud = i - inicio;

            mostrar_token("PREPROCESADOR", texto + inicio, longitud,
                          numero_linea, inicio + 1);

            tokens_preprocesador++;

            if (strncmp(texto + posicion_nombre, "include", 7) == 0 &&
                !isalnum((unsigned char)texto[posicion_nombre + 7]) &&
                texto[posicion_nombre + 7] != '_') {
                espera_cabecera = 1;
            }

            continue;
        }

        /*
         * Reconoce los archivos de cabecera incluidos con < > o " ".
         */
        if (espera_cabecera) {
            if (texto[i] == '<') {
                i++;

                while (texto[i] != '\0' && texto[i] != '\n' &&
                       texto[i] != '>') {
                    i++;
                }

                if (texto[i] == '>') {
                    i++;
                }

                longitud = i - inicio;

                mostrar_token("CABECERA", texto + inicio, longitud,
                              numero_linea, inicio + 1);

                tokens_cabeceras++;
                espera_cabecera = 0;
                continue;
            }

            if (texto[i] == '"') {
                i++;

                while (texto[i] != '\0' && texto[i] != '\n') {
                    if (texto[i] == '\\' && texto[i + 1] != '\0') {
                        i += 2;
                    } else if (texto[i] == '"') {
                        i++;
                        break;
                    } else {
                        i++;
                    }
                }

                longitud = i - inicio;

                mostrar_token("CABECERA", texto + inicio, longitud,
                              numero_linea, inicio + 1);

                tokens_cabeceras++;
                espera_cabecera = 0;
                continue;
            }

            if (texto[i] != ' ' && texto[i] != '\t') {
                espera_cabecera = 0;
            }
        }

        /*
         * Reconoce cadenas y caracteres, incluyendo prefijos como L y u8.
         */
        prefijo = longitud_prefijo_literal(texto + i);

        if (texto[i] == '"' || texto[i] == '\'' || prefijo > 0) {
            char comilla;
            int es_caracter;

            i += prefijo;
            comilla = texto[i];
            es_caracter = (comilla == '\'');
            i++;

            while (texto[i] != '\0' && texto[i] != '\n') {
                if (texto[i] == '\\' && texto[i + 1] != '\0') {
                    i += 2;
                } else if (texto[i] == comilla) {
                    i++;
                    break;
                } else {
                    i++;
                }
            }

            longitud = i - inicio;

            if (es_caracter) {
                mostrar_token("CARACTER", texto + inicio, longitud,
                              numero_linea, inicio + 1);
                tokens_caracteres++;
            } else {
                mostrar_token("CADENA", texto + inicio, longitud,
                              numero_linea, inicio + 1);
                tokens_cadenas++;
            }

            continue;
        }

        /*
         * Reconoce identificadores y palabras reservadas.
         */
        if (isalpha((unsigned char)texto[i]) || texto[i] == '_') {
            i++;

            while (isalnum((unsigned char)texto[i]) ||
                   texto[i] == '_') {
                i++;
            }

            longitud = i - inicio;

            if (es_palabra_reservada(texto + inicio, longitud)) {
                mostrar_token("PALABRA RESERVADA", texto + inicio,
                              longitud, numero_linea, inicio + 1);
                tokens_reservadas++;
            } else {
                mostrar_token("IDENTIFICADOR", texto + inicio,
                              longitud, numero_linea, inicio + 1);
                tokens_identificadores++;
            }

            continue;
        }

        /*
         * Reconoce literales numericos enteros y de punto flotante.
         */
        if (isdigit((unsigned char)texto[i]) ||
            (texto[i] == '.' &&
             isdigit((unsigned char)texto[i + 1]))) {
            longitud = longitud_numero(texto + i);

            if (longitud > 0) {
                i += longitud;

                mostrar_token("NUMERO", texto + inicio, longitud,
                              numero_linea, inicio + 1);

                tokens_numeros++;
                continue;
            }
        }

        /*
         * Los operadores se revisan antes que los separadores
         * para reconocer correctamente el operador de tres puntos (...).
         */
        longitud = longitud_operador(texto + i);

        if (longitud > 0) {
            i += longitud;

            mostrar_token("OPERADOR", texto + inicio, longitud,
                          numero_linea, inicio + 1);

            tokens_operadores++;
            continue;
        }

        if (strchr("(){}[]", texto[i]) != NULL) {
            i++;

            mostrar_token("DELIMITADOR", texto + inicio, 1,
                          numero_linea, inicio + 1);

            tokens_delimitadores++;
            continue;
        }

        if (strchr(",;.", texto[i]) != NULL) {
            i++;

            mostrar_token("SEPARADOR", texto + inicio, 1,
                          numero_linea, inicio + 1);

            tokens_separadores++;
            continue;
        }

        /*
         * Cualquier caracter que no corresponda a las categorias
         * anteriores se registra como token desconocido.
         */
        i++;

        mostrar_token("TOKEN DESCONOCIDO", texto + inicio, 1,
                      numero_linea, inicio + 1);

        tokens_desconocidos++;
    }
}

/*
 * No recibe parametros.
 * Muestra el total de tokens encontrados y la cantidad correspondiente
 * a cada categoria durante el analisis lexico.
 * No retorna ningun valor.
 */
static void mostrar_resumen_tokens(void) {
    printf("\n========== RESUMEN DE TOKENIZACION ============\n");
    printf("Total de tokens:             %lld\n", total_tokens);
    printf("Palabras reservadas:         %lld\n", tokens_reservadas);
    printf("Identificadores:             %lld\n", tokens_identificadores);
    printf("Numeros:                     %lld\n", tokens_numeros);
    printf("Cadenas:                     %lld\n", tokens_cadenas);
    printf("Caracteres:                  %lld\n", tokens_caracteres);
    printf("Operadores:                  %lld\n", tokens_operadores);
    printf("Delimitadores:               %lld\n", tokens_delimitadores);
    printf("Separadores:                 %lld\n", tokens_separadores);
    printf("Directivas de preprocesador: %lld\n", tokens_preprocesador);
    printf("Archivos de cabecera:        %lld\n", tokens_cabeceras);
    printf("Tokens desconocidos:         %lld\n", tokens_desconocidos);
}

/*
 * Recibe un simbolo de apertura y su posicion dentro del archivo.
 * Guarda el delimitador en la pila para comprobar posteriormente
 * que tenga un cierre correspondiente.
 * Si la pila alcanza su capacidad maxima, registra un error.
 * No retorna ningun valor.
 */
static void apilar_delimitador(char simbolo, int linea, int columna) {
    if (cima >= MAX_PILA - 1) {
        registrar_diagnostico(linea, columna, ERROR, "Delimitadores",
                              "Se alcanzo el limite de delimitadores.");
        return;
    }

    cima++;

    pila[cima].simbolo = simbolo;
    pila[cima].linea = linea;
    pila[cima].columna = columna;
}

/*
 * Recibe un simbolo de cierre y su posicion dentro del archivo.
 * Comprueba si existe una apertura previa y si ambos delimitadores
 * corresponden al mismo tipo.
 * Si encuentra una inconsistencia, registra un diagnostico.
 * No retorna ningun valor.
 */
static void cerrar_delimitador(char simbolo, int linea, int columna) {
    char esperado;

    if (cima < 0) {
        registrar_diagnostico(linea, columna, ERROR, "Delimitadores",
                              "Se encontro un cierre sin apertura correspondiente.");
        return;
    }

    if (simbolo == ')') {
        esperado = '(';
    } else if (simbolo == '}') {
        esperado = '{';
    } else {
        esperado = '[';
    }

    if (pila[cima].simbolo != esperado) {
        registrar_diagnostico(linea, columna, ERROR, "Delimitadores",
                              "Los delimitadores no coinciden.");

        /*
         * Se retira la apertura incorrecta para reducir errores
         * adicionales provocados por el mismo problema.
         */
        cima--;
        return;
    }

    cima--;
}

/*
 * Recibe una linea de codigo y su numero de linea.
 * Recorre los caracteres para localizar parentesis, llaves y corchetes.
 * Ignora los delimitadores que aparezcan dentro de cadenas, caracteres
 * o comentarios, y utiliza la pila para comprobar su correspondencia.
 * No retorna ningun valor.
 */
static void analizar_linea(const char *texto, int numero_linea) {
    int dentro_cadena = 0;
    int dentro_caracter = 0;
    int escape = 0;

    for (int i = 0; texto[i] != '\0'; i++) {
        char actual = texto[i];
        char siguiente = texto[i + 1];

        if (dentro_comentario_bloque) {
            if (actual == '*' && siguiente == '/') {
                dentro_comentario_bloque = 0;
                i++;
            }

            continue;
        }

        if (escape) {
            escape = 0;
            continue;
        }

        if ((dentro_cadena || dentro_caracter) && actual == '\\') {
            escape = 1;
            continue;
        }

        if (!dentro_caracter && actual == '"') {
            dentro_cadena = !dentro_cadena;
            continue;
        }

        if (!dentro_cadena && actual == '\'') {
            dentro_caracter = !dentro_caracter;
            continue;
        }

        if (dentro_cadena || dentro_caracter) {
            continue;
        }

        if (actual == '/' && siguiente == '/') {
            break;
        }

        if (actual == '/' && siguiente == '*') {
            dentro_comentario_bloque = 1;
            i++;
            continue;
        }

        if (actual == '(' || actual == '{' || actual == '[') {
            apilar_delimitador(actual, numero_linea, i + 1);
        } else if (actual == ')' || actual == '}' || actual == ']') {
            cerrar_delimitador(actual, numero_linea, i + 1);
        }
    }
}

/*
 * Recibe el numero de la ultima linea analizada.
 * Comprueba si quedo algun comentario de bloque sin cerrar y revisa
 * si existen delimitadores de apertura pendientes en la pila.
 * Registra los errores encontrados y vacia la pila.
 * No retorna ningun valor.
 */
static void finalizar_analisis_lexico(int ultima_linea) {
    if (dentro_comentario_bloque) {
        registrar_diagnostico(ultima_linea, 1, ERROR, "Comentarios",
                              "Existe un comentario de bloque sin cerrar.");
    }

    while (cima >= 0) {
        registrar_diagnostico(pila[cima].linea, pila[cima].columna,
                              ERROR, "Delimitadores",
                              "Existe un delimitador de apertura sin cerrar.");
        cima--;
    }
}

/*
 * Recibe el total de lineas, las lineas vacias y las lineas con contenido.
 * Muestra las estadisticas generales relacionadas con la estructura
 * del archivo analizado.
 * No retorna ningun valor.
 */
static void mostrar_estadisticas_archivo(
    int lineas, int vacias, int contenido
) {
    printf("\n========== ESTADISTICAS DEL ARCHIVO ==========\n");
    printf("Total de lineas:             %d\n", lineas);
    printf("Lineas vacias:               %d\n", vacias);
    printf("Lineas con contenido:        %d\n", contenido);
}

/*
 * Recibe el total de caracteres, la longitud maxima y el numero
 * de la linea mas extensa.
 * Muestra las metricas relacionadas con la longitud del codigo fuente.
 * No retorna ningun valor.
 */
static void mostrar_metricas_adicionales(
    long long caracteres, int longitud_maxima, int linea_maxima
) {
    printf("\n========== METRICAS ADICIONALES ==============\n");
    printf("Total de caracteres:         %lld\n", caracteres);
    printf("Longitud maxima de linea:    %d\n", longitud_maxima);
    printf("Numero de linea mas larga:   %d\n", linea_maxima);
}

/*
 * Recibe los contadores de espacios y tabulaciones.
 * Muestra la cantidad de cada tipo de espacio en blanco encontrada
 * durante la lectura del archivo.
 * No retorna ningun valor.
 */
static void mostrar_espacios_y_tab(
    long long total_espacios, long long total_tab
) {
    printf("\n========== ESPACIOS Y TABULACIONES ===========\n");
    printf("Total de espacios:           %lld\n", total_espacios);
    printf("Total de tabulaciones:       %lld\n", total_tab);
}

/*
 * Recibe el numero de lineas que contienen comentarios.
 * Muestra el resultado del analisis de comentarios del archivo.
 * No retorna ningun valor.
 */
static void mostrar_estadisticas_comentarios(int lineas_comentario) {
    printf("\n========== ANALISIS DE COMENTARIOS ===========\n");
    printf("Lineas que contienen comentarios: %d\n",
           lineas_comentario);
}

/*
 * No recibe parametros.
 * Recorre el arreglo de diagnosticos y muestra los errores y advertencias
 * encontrados por las revisiones propias del analizador.
 * No incluye en este listado los mensajes generados por GCC.
 * No retorna ningun valor.
 */
static void mostrar_resultados_propios(void) {
    printf("\n========== RESULTADOS DEL ANALISIS PROPIO =====\n");

    if (total_diagnosticos == 0) {
        printf("No se detectaron errores propios del analizador.\n");
        return;
    }

    for (int i = 0; i < total_diagnosticos; i++) {
        Diagnostico *d = &diagnosticos[i];

        printf("[%s] Linea %d, columna %d: %s\n",
               d->severidad == ERROR ? "ERROR" : "ADVERTENCIA",
               d->linea, d->columna, d->descripcion);
    }
}

/*
 * Recibe el nombre o la ruta del archivo que se desea verificar.
 * Crea un proceso hijo para ejecutar GCC con las opciones de revision
 * sintactica y captura sus mensajes de salida.
 * Cuenta por separado los errores y las advertencias reportados por GCC.
 * Actualiza las variables globales con el resultado de la comprobacion.
 * No retorna ningun valor.
 */
static void revisar_con_gcc(const char *archivo) {
    int descriptores[2];
    pid_t proceso;
    int estado;

    printf("\n========== VERIFICACION CON GCC ==============\n");

    gcc_correcto = 0;
    gcc_errores = 0;
    gcc_advertencias = 0;

    if (pipe(descriptores) < 0) {
        perror("No se pudo crear el canal de comunicacion");
        return;
    }

    proceso = fork();

    if (proceso < 0) {
        perror("No se pudo iniciar el proceso GCC");
        close(descriptores[0]);
        close(descriptores[1]);
        return;
    }

    if (proceso == 0) {
        close(descriptores[0]);

        dup2(descriptores[1], STDOUT_FILENO);
        dup2(descriptores[1], STDERR_FILENO);

        close(descriptores[1]);

        execlp("gcc", "gcc", "-std=c11", "-Wall", "-Wextra",
               "-Wpedantic", "-fsyntax-only", archivo, (char *)NULL);

        perror("No se pudo ejecutar GCC");
        _exit(127);
    }

    close(descriptores[1]);

    FILE *salida = fdopen(descriptores[0], "r");

    if (salida == NULL) {
        perror("No se pudo leer la salida de GCC");
        close(descriptores[0]);
        waitpid(proceso, &estado, 0);
        return;
    }

    char mensaje[2048];

    while (fgets(mensaje, sizeof(mensaje), salida) != NULL) {
        printf("%s", mensaje);

        if (strstr(mensaje, "error:") != NULL) {
            gcc_errores++;
        }

        if (strstr(mensaje, "warning:") != NULL) {
            gcc_advertencias++;
        }
    }

    fclose(salida);

    if (waitpid(proceso, &estado, 0) < 0) {
        perror("Error al esperar el proceso GCC");
        return;
    }

    if (WIFEXITED(estado) && WEXITSTATUS(estado) == 0) {
        gcc_correcto = 1;
        printf("GCC finalizo la revision sin errores de compilacion.\n");
    } else {
        gcc_correcto = 0;
        printf("GCC reporto errores o no pudo completar la revision.\n");
    }

    printf("Errores reportados por GCC:      %d\n", gcc_errores);
    printf("Advertencias reportadas por GCC: %d\n", gcc_advertencias);
}

/*
 * No recibe parametros.
 * Cuenta los errores y advertencias registrados por el analizador.
 * Tambien presenta los resultados independientes obtenidos con GCC.
 * Determina si el codigo puede considerarse correcto de acuerdo
 * con ambas revisiones.
 * No retorna ningun valor.
 */
static void mostrar_resumen_final(void) {
    int errores_propios = 0;
    int advertencias_propias = 0;

    for (int i = 0; i < total_diagnosticos; i++) {
        if (diagnosticos[i].severidad == ERROR) {
            errores_propios++;
        } else {
            advertencias_propias++;
        }
    }

    printf("\n=============== RESUMEN FINAL =================\n");

    printf("Errores del analizador:       %d\n", errores_propios);
    printf("Advertencias del analizador:  %d\n", advertencias_propias);
    printf("Errores de GCC:               %d\n", gcc_errores);
    printf("Advertencias de GCC:          %d\n", gcc_advertencias);

    if (errores_propios == 0 &&
        advertencias_propias == 0 &&
        gcc_correcto &&
        gcc_errores == 0 &&
        gcc_advertencias == 0 &&
        tokens_desconocidos == 0) {
        printf("\nCODIGO CORRECTO\n");
    } else {
        printf("\nSE DETECTARON OBSERVACIONES EN EL CODIGO\n");
    }
}

/*
 * Recibe los totales de lineas, lineas vacias, lineas con contenido
 * y lineas que contienen comentarios.
 * Calcula los porcentajes de contenido y comentarios con respecto
 * al total de lineas y muestra el reporte general del analisis.
 * No retorna ningun valor.
 */
static void mostrar_reporte_general(
    int total_lineas, int lineas_vacias,
    int lineas_con_contenido, int lineas_comentario
) {
    double porcentaje_comentarios = 0.0;
    double porcentaje_contenido = 0.0;

    if (total_lineas > 0) {
        porcentaje_comentarios =
            (double)lineas_comentario * 100.0 / total_lineas;

        porcentaje_contenido =
            (double)lineas_con_contenido * 100.0 / total_lineas;
    }

    printf("\n===============================================\n");
    printf("              REPORTE GENERAL FINAL            \n");
    printf("===============================================\n");

    printf("Total de lineas analizadas:       %d\n", total_lineas);
    printf("Lineas vacias:                    %d\n", lineas_vacias);
    printf("Lineas con contenido:             %d\n",
           lineas_con_contenido);
    printf("Lineas con comentarios:           %d\n",
           lineas_comentario);

    printf("\nPorcentaje de lineas con contenido: %.2f%%\n",
           porcentaje_contenido);

    printf("Porcentaje de lineas con comentarios: %.2f%%\n",
           porcentaje_comentarios);

    printf("\n-----------------------------------------------\n");
    printf("El analisis del archivo ha finalizado.\n");
    printf("Gracias por utilizar el analizador de codigo.\n");
    printf("===============================================\n");
}

/*
 * No recibe parametros.
 * Solicita el nombre del archivo .c, lo abre y coordina las distintas
 * etapas del analisis: lectura, estadisticas, comentarios, tokenizacion,
 * delimitadores, diagnosticos y verificacion con GCC.
 * Muestra el reporte final y retorna 0 si el proceso termina correctamente.
 * Retorna 1 cuando ocurre un problema al solicitar o abrir el archivo.
 */
int main(void) {
    char archivo[MAX_NOMBRE];
    char texto[MAX_LINEA];

    int total_lineas = 0;
    int lineas_vacias = 0;
    int lineas_con_contenido = 0;
    int lineas_comentario = 0;
    int longitud_maxima = 0;
    int linea_maxima = 0;

    long long total_caracteres = 0;
    long long total_espacios = 0;
    long long total_tab = 0;

    int dentro_bloque_comentario = 0;

    printf("===============================================\n");
    printf("       ANALIZADOR DE CODIGO FUENTE EN C        \n");
    printf("===============================================\n");

    printf("\nIngrese el nombre del archivo .c: ");

    if (fgets(archivo, sizeof(archivo), stdin) == NULL) {
        printf("No se pudo leer el nombre del archivo.\n");
        return 1;
    }

    archivo[strcspn(archivo, "\n")] = '\0';

    if (strlen(archivo) == 0) {
        printf("El nombre del archivo no puede estar vacio.\n");
        return 1;
    }

    /* Comprueba que el archivo tenga la extension .c. */
    const char *extension = strrchr(archivo, '.');

    if (extension == NULL || strcmp(extension, ".c") != 0) {
        printf("El archivo debe tener la extension .c\n");
        return 1;
    }

    FILE *entrada = fopen(archivo, "r");

    if (entrada == NULL) {
        perror("No se pudo abrir el archivo");
        return 1;
    }

    printf("\nAnalizando archivo: %s\n", archivo);

    printf("\n================ TABLA DE TOKENS ================\n");
    printf("%-18s | %-24s | %5s | %5s\n",
           "TIPO", "TOKEN", "LINEA", "COLUMNA");

    printf("---------------------------------------------------------------\n");

    /*
     * Lee el archivo linea por linea y ejecuta los analisis
     * correspondientes sobre cada fragmento de codigo.
     */
    while (fgets(texto, sizeof(texto), entrada) != NULL) {
        total_lineas++;

        int longitud = contar_caracteres_linea(texto);

        total_caracteres += longitud;

        if (es_linea_vacia(texto)) {
            lineas_vacias++;
        } else {
            lineas_con_contenido++;
        }

        if (longitud > longitud_maxima) {
            longitud_maxima = longitud;
            linea_maxima = total_lineas;
        }

        contar_espacios_y_tabulaciones(
            texto, &total_espacios, &total_tab
        );

        if (analizar_comentarios(texto, &dentro_bloque_comentario)) {
            lineas_comentario++;
        }

        tokenizar_linea(texto, total_lineas);
        analizar_linea(texto, total_lineas);
    }

    if (ferror(entrada)) {
        printf("\nOcurrio un error al leer el archivo.\n");
        fclose(entrada);
        return 1;
    }

    fclose(entrada);

    /* Realiza las comprobaciones que requieren llegar al final del archivo. */
    finalizar_analisis_lexico(total_lineas);

    /* Presenta los resultados de las diferentes etapas del analisis. */
    mostrar_resumen_tokens();

    mostrar_estadisticas_archivo(
        total_lineas, lineas_vacias, lineas_con_contenido
    );

    mostrar_metricas_adicionales(
        total_caracteres, longitud_maxima, linea_maxima
    );

    mostrar_espacios_y_tab(total_espacios, total_tab);

    mostrar_estadisticas_comentarios(lineas_comentario);

    mostrar_resultados_propios();

    revisar_con_gcc(archivo);

    mostrar_resumen_final();

    mostrar_reporte_general(
        total_lineas,
        lineas_vacias,
        lineas_con_contenido,
        lineas_comentario
    );

    return 0;
}

