#include <winsock2.h>
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "ws2_32.lib")

// Identificadores de controles de la interfaz grafica del servidor.
#define ID_INICIAR 101
#define ID_LOG 102
#define ID_ESTADO 103
#define ID_FINALIZAR 104
#define ID_CANTIDAD_JUGADORES 105
#define ID_LISTA_JUGADORES 106
#define ID_CANTIDAD_REVANCHA 107
#define ID_PREGUNTAS_REVANCHA 108
#define ID_PREGUNTA_REVANCHA 109
#define ID_RESPUESTA_REVANCHA 110
#define ID_AGREGAR_PREGUNTA_REVANCHA 111
#define WM_LOG_SERVIDOR (WM_APP + 1)
#define WM_ESTADO_SERVIDOR (WM_APP + 2)

// Guarda los datos de cada jugador conectado al servidor.
struct Jugador {
    SOCKET socket = INVALID_SOCKET;
    std::string nombre;
    int puntos = 0;
    bool conectado = true;
    std::string pendiente;
};

// Guarda cada pregunta con su respuesta correcta.
struct Pregunta {
    std::string texto;
    std::string respuesta;
};

// Variables globales de la ventana, sockets y estado general del servidor.
HWND hVentana, hLog, hEstado, hIniciar, hFinalizar, hCantidadJugadores;
HWND hListaJugadores, hCantidadRevancha, hPreguntasRevancha;
HWND hPreguntaRevancha, hRespuestaRevancha, hAgregarPreguntaRevancha;
SOCKET socketServidor = INVALID_SOCKET;
std::vector<Jugador> jugadores;
bool servidorActivo = false;
int cantidadJugadoresConfigurada = 2;
HBRUSH brochaFondo = CreateSolidBrush(RGB(18, 32, 47));
HBRUSH brochaPanel = CreateSolidBrush(RGB(235, 245, 255));

void actualizarListaJugadores();
void reiniciarPuntajes();
bool ganarPorSerUnicoJugador();
bool terminarSiQuedaUnSoloJugador();
std::vector<Pregunta> preguntasBase();
std::vector<Pregunta> leerPreguntasRevancha();
void agregarPreguntaRevanchaDesdeCampos(HWND hwnd);
void logServidor(const std::string& texto);
std::string recortar(const std::string& texto);
std::string limpiar(const std::string& texto);
int leerCantidadRevanchaConfigurada();
int contarPreguntasAgregadas();

std::string formatearSegundos(int milisegundos) {
    std::ostringstream salida;
    salida << std::fixed << std::setprecision(2) << (milisegundos / 1000.0);
    return salida.str();
}

// Preguntas normales de la primera partida.
std::vector<Pregunta> preguntasBase() {
    return {
        {"Cual es la capital de Francia?", "paris"},
        {"Cuanto es 5 + 7?", "12"},
        {"Que lenguaje estamos usando?", "c++"},
        {"Cuantos bits tiene un byte?", "8"},
        {"Cual es el planeta rojo?", "marte"},
        {"Cuanto es 9 x 3?", "27"},
        {"Que protocolo usamos con sockets TCP?", "tcp"},
        {"Cual es la capital de Argentina?", "buenos aires"},
        {"Cuantos lados tiene un triangulo?", "3"},
        {"Como se llama el boton para responder primero?", "buzzer"}
    };
}

// Lee texto desde un control EDIT de Win32.
std::string leerTextoControl(HWND control) {
    int largo = GetWindowTextLengthA(control);
    std::string texto(largo + 1, '\0');
    GetWindowTextA(control, &texto[0], largo + 1);
    texto.resize(largo);
    return texto;
}

// Quita espacios al inicio y al final sin cambiar mayusculas ni minusculas.
std::string recortar(const std::string& texto) {
    size_t inicio = 0;
    while (inicio < texto.size() && std::isspace((unsigned char)texto[inicio])) inicio++;

    size_t fin = texto.size();
    while (fin > inicio && std::isspace((unsigned char)texto[fin - 1])) fin--;

    return texto.substr(inicio, fin - inicio);
}

// Lee las preguntas de revancha escritas por el servidor.
// Formato: una pregunta por linea usando "pregunta|respuesta".
std::vector<Pregunta> leerPreguntasRevancha() {
    int cantidad = leerCantidadRevanchaConfigurada();

    std::string texto = leerTextoControl(hPreguntasRevancha);
    std::istringstream entrada(texto);
    std::string linea;
    std::vector<Pregunta> preguntas;

    while (std::getline(entrada, linea) && (int)preguntas.size() < cantidad) {
        if (!linea.empty() && linea.back() == '\r') linea.pop_back();
        if (linea.empty()) continue;

        size_t separador = linea.find('|');
        if (separador == std::string::npos) continue;

        std::string textoPregunta = linea.substr(0, separador);
        std::string respuesta = linea.substr(separador + 1);

        if (!textoPregunta.empty() && !respuesta.empty()) {
            preguntas.push_back({textoPregunta, respuesta});
        }
    }

    logServidor("Preguntas de revancha cargadas: " + std::to_string(preguntas.size()));
    return preguntas;
}

// Lee la cantidad maxima de preguntas que el servidor quiere para la revancha.
int leerCantidadRevanchaConfigurada() {
    char textoCantidad[16];
    GetWindowTextA(hCantidadRevancha, textoCantidad, sizeof(textoCantidad));
    int cantidad = atoi(textoCantidad);

    if (cantidad < 1) cantidad = 1;
    if (cantidad > 20) cantidad = 20;

    return cantidad;
}

// Cuenta las preguntas validas ya agregadas en la lista de revancha.
int contarPreguntasAgregadas() {
    std::string texto = leerTextoControl(hPreguntasRevancha);
    std::istringstream entrada(texto);
    std::string linea;
    int total = 0;

    while (std::getline(entrada, linea)) {
        if (!linea.empty() && linea.back() == '\r') linea.pop_back();
        if (linea.empty()) continue;

        size_t separador = linea.find('|');
        if (separador == std::string::npos) continue;

        std::string textoPregunta = recortar(linea.substr(0, separador));
        std::string respuesta = recortar(linea.substr(separador + 1));

        if (!textoPregunta.empty() && !respuesta.empty()) {
            total++;
        }
    }

    return total;
}

// Agrega una pregunta de revancha usando campos separados para que sea mas claro.
void agregarPreguntaRevanchaDesdeCampos(HWND hwnd) {
    std::string pregunta = recortar(leerTextoControl(hPreguntaRevancha));
    std::string respuesta = limpiar(leerTextoControl(hRespuestaRevancha));
    int cantidadMaxima = leerCantidadRevanchaConfigurada();
    int preguntasAgregadas = contarPreguntasAgregadas();

    if (pregunta.empty() || respuesta.empty()) {
        MessageBoxA(hwnd,
                    "Debes escribir la pregunta y la respuesta antes de agregarla.",
                    "Faltan datos",
                    MB_OK | MB_ICONWARNING);
        return;
    }

    if (preguntasAgregadas >= cantidadMaxima) {
        MessageBoxA(hwnd,
                    "Ya agregaste la cantidad de preguntas indicada para la revancha.",
                    "Limite alcanzado",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }

    std::string preguntasActuales = leerTextoControl(hPreguntasRevancha);
    if (!preguntasActuales.empty() &&
        (preguntasActuales.size() < 2 ||
         preguntasActuales.substr(preguntasActuales.size() - 2) != "\r\n")) {
        preguntasActuales += "\r\n";
    }

    preguntasActuales += pregunta + "|" + respuesta;
    SetWindowTextA(hPreguntasRevancha, preguntasActuales.c_str());
    SetWindowTextA(hPreguntaRevancha, "");
    SetWindowTextA(hRespuestaRevancha, "");
    SetFocus(hPreguntaRevancha);
}

// Envia texto desde el hilo del servidor hacia la interfaz sin congelarla.
void publicar(HWND hwnd, UINT tipo, const std::string& texto) {
    std::string* copia = new std::string(texto);
    PostMessage(hwnd, tipo, 0, (LPARAM)copia);
}

void logServidor(const std::string& texto) {
    publicar(hVentana, WM_LOG_SERVIDOR, texto);
}

void estadoServidor(const std::string& texto) {
    publicar(hVentana, WM_ESTADO_SERVIDOR, texto);
}

// Agrega una linea al cuadro grande de registro del servidor.
void agregarLog(HWND hEdit, const std::string& texto) {
    int largo = GetWindowTextLengthA(hEdit);
    SendMessageA(hEdit, EM_SETSEL, largo, largo);
    SendMessageA(hEdit, EM_REPLACESEL, FALSE, (LPARAM)(texto + "\r\n").c_str());
}

// Normaliza respuestas: quita espacios y convierte a minusculas.
std::string limpiar(const std::string& texto) {
    size_t inicio = 0;
    while (inicio < texto.size() && std::isspace((unsigned char)texto[inicio])) inicio++;

    size_t fin = texto.size();
    while (fin > inicio && std::isspace((unsigned char)texto[fin - 1])) fin--;

    std::string resultado = texto.substr(inicio, fin - inicio);
    std::transform(resultado.begin(), resultado.end(), resultado.begin(),
                   [](unsigned char c) { return (char)std::tolower(c); });
    return resultado;
}

// Protocolo de mensajes: todos los mensajes terminan en salto de linea.
void enviarLinea(SOCKET socket, const std::string& mensaje) {
    std::string paquete = mensaje + "\n";
    send(socket, paquete.c_str(), (int)paquete.size(), 0);
}

// Envia un mismo mensaje a todos los jugadores que siguen conectados.
void enviarATodos(const std::string& mensaje) {
    for (Jugador& jugador : jugadores) {
        if (jugador.conectado) {
            enviarLinea(jugador.socket, mensaje);
        }
    }
}

// Cuenta solamente a los jugadores que no fueron eliminados por desconexion.
int contarJugadoresActivos() {
    int activos = 0;
    for (const Jugador& jugador : jugadores) {
        if (jugador.conectado) activos++;
    }
    return activos;
}

// Cierra la partida y los sockets cuando se pulsa finalizar o no quedan jugadores.
void finalizarServidor(const std::string& motivo) {
    servidorActivo = false;
    logServidor("Servidor finalizado: " + motivo);
    estadoServidor("Servidor finalizado.");

    enviarATodos("END|Servidor finalizado: " + motivo);

    for (Jugador& jugador : jugadores) {
        if (jugador.conectado) {
            jugador.conectado = false;
            closesocket(jugador.socket);
        }
    }

    if (socketServidor != INVALID_SOCKET) {
        closesocket(socketServidor);
        socketServidor = INVALID_SOCKET;
    }

    EnableWindow(hFinalizar, FALSE);
    EnableWindow(hIniciar, TRUE);
    EnableWindow(hCantidadJugadores, TRUE);
    EnableWindow(hCantidadRevancha, TRUE);
    EnableWindow(hPreguntasRevancha, TRUE);
    EnableWindow(hPreguntaRevancha, TRUE);
    EnableWindow(hRespuestaRevancha, TRUE);
    EnableWindow(hAgregarPreguntaRevancha, TRUE);
}

// Si un jugador se desconecta, queda eliminado de la partida.
void marcarDesconectado(Jugador& jugador) {
    if (!jugador.conectado) return;

    jugador.conectado = false;
    closesocket(jugador.socket);
    logServidor("Se desconecto y fue eliminado: " + jugador.nombre);
    enviarATodos("INFO|" + jugador.nombre + " se desconecto y fue eliminado de la partida.");
    actualizarListaJugadores();

    if (contarJugadoresActivos() == 0) {
        finalizarServidor("no quedan jugadores conectados");
    }
}

// Recibe una linea completa desde un cliente.
bool recibirLinea(Jugador& jugador, std::string& linea) {
    char buffer[512];

    while (true) {
        size_t pos = jugador.pendiente.find('\n');
        if (pos != std::string::npos) {
            linea = jugador.pendiente.substr(0, pos);
            if (!linea.empty() && linea.back() == '\r') linea.pop_back();
            jugador.pendiente.erase(0, pos + 1);

            if (linea == "DISCONNECT") {
                marcarDesconectado(jugador);
                return false;
            }

            return true;
        }

        int bytes = recv(jugador.socket, buffer, sizeof(buffer) - 1, 0);
        if (bytes <= 0) {
            marcarDesconectado(jugador);
            return false;
        }

        buffer[bytes] = '\0';
        jugador.pendiente += buffer;
    }
}

// Espera un mensaje de un jugador especifico, usado para recibir respuestas.
bool esperarMensaje(int indiceJugador, int segundos, std::string& linea) {
    Jugador& jugador = jugadores[indiceJugador];
    if (!jugador.conectado) return false;

    size_t pos = jugador.pendiente.find('\n');
    if (pos != std::string::npos) {
        linea = jugador.pendiente.substr(0, pos);
        if (!linea.empty() && linea.back() == '\r') linea.pop_back();
        jugador.pendiente.erase(0, pos + 1);

        if (linea == "DISCONNECT") {
            marcarDesconectado(jugador);
            return false;
        }

        return true;
    }

    fd_set lectura;
    FD_ZERO(&lectura);
    FD_SET(jugador.socket, &lectura);

    timeval tiempo;
    tiempo.tv_sec = segundos;
    tiempo.tv_usec = 0;

    int listo = select(0, &lectura, NULL, NULL, &tiempo);
    if (listo > 0 && FD_ISSET(jugador.socket, &lectura)) {
        return recibirLinea(jugador, linea);
    }

    return false;
}

// Revisa todos los sockets y devuelve el jugador que pulso primero el buzzer.
// Tambien calcula cuanto tiempo tardo desde que se envio la pregunta.
int esperarBuzzer(int segundos, int& tiempoBuzzerMs) {
    auto inicio = std::chrono::steady_clock::now();
    auto fin = inicio + std::chrono::seconds(segundos);
    tiempoBuzzerMs = -1;

    while (std::chrono::steady_clock::now() < fin) {
        fd_set lectura;
        FD_ZERO(&lectura);

        bool hayConectados = false;
        for (Jugador& jugador : jugadores) {
            if (jugador.conectado) {
                FD_SET(jugador.socket, &lectura);
                hayConectados = true;
            }
        }

        if (!hayConectados) return -1;

        timeval tiempo;
        tiempo.tv_sec = 1;
        tiempo.tv_usec = 0;

        int listo = select(0, &lectura, NULL, NULL, &tiempo);
        if (listo <= 0) continue;

        for (int i = 0; i < (int)jugadores.size(); i++) {
            if (jugadores[i].conectado && FD_ISSET(jugadores[i].socket, &lectura)) {
                std::string linea;
                if (!recibirLinea(jugadores[i], linea)) continue;

                if (linea == "BUZZ") {
                    auto ahora = std::chrono::steady_clock::now();
                    tiempoBuzzerMs =
                        (int)std::chrono::duration_cast<std::chrono::milliseconds>(ahora - inicio).count();
                    return i;
                }
            }
        }
    }

    return -1;
}

// Devuelve los indices de jugadores ordenados por puntaje, de mayor a menor.
std::vector<int> rankingJugadores() {
    std::vector<int> indices;

    for (int i = 0; i < (int)jugadores.size(); i++) {
        indices.push_back(i);
    }

    std::sort(indices.begin(), indices.end(), [](int a, int b) {
        if (jugadores[a].conectado != jugadores[b].conectado) {
            return jugadores[a].conectado > jugadores[b].conectado;
        }
        if (jugadores[a].puntos != jugadores[b].puntos) {
            return jugadores[a].puntos > jugadores[b].puntos;
        }
        return jugadores[a].nombre < jugadores[b].nombre;
    });

    return indices;
}

// Prepara el ranking de posiciones para enviarlo a todos los clientes.
std::string tablaPosiciones() {
    std::ostringstream salida;
    salida << "SCORES|";

    bool primero = true;
    std::vector<int> ranking = rankingJugadores();

    for (int indice : ranking) {
        if (!jugadores[indice].conectado) continue;
        if (!primero) salida << ";";
        salida << jugadores[indice].nombre << "=" << jugadores[indice].puntos;
        primero = false;
    }

    if (primero) {
        salida << "Sin jugadores activos";
    }

    return salida.str();
}

// Actualiza la lista fija de jugadores y puntajes en la ventana del servidor.
void actualizarListaJugadores() {
    if (hListaJugadores == NULL) return;

    std::string texto = "Ranking de jugadores\r\n";
    texto += "--------------------\r\n";

    if (jugadores.empty()) {
        texto += "Sin jugadores registrados\r\n";
    }

    int posicion = 1;
    std::vector<int> ranking = rankingJugadores();

    for (int indice : ranking) {
        const Jugador& jugador = jugadores[indice];
        texto += std::to_string(posicion) + ". " + jugador.nombre + " - ";
        if (jugador.conectado) {
            texto += std::to_string(jugador.puntos) + " puntos";
        } else {
            texto += "eliminado";
        }
        texto += "\r\n";
        posicion++;
    }

    SetWindowTextA(hListaJugadores, texto.c_str());
}

// Reinicia los puntos para dejar listo el marcador despues de terminar.
void reiniciarPuntajes() {
    for (Jugador& jugador : jugadores) {
        jugador.puntos = 0;
    }

    actualizarListaJugadores();
    enviarATodos(tablaPosiciones());
    logServidor("Puntajes reiniciados a 0.");
}

// Muestra la tabla de posiciones en la interfaz del servidor.
void mostrarTablaEnServidor() {
    logServidor("Ranking de posiciones:");
    std::vector<int> ranking = rankingJugadores();

    for (int indice : ranking) {
        const Jugador& jugador = jugadores[indice];
        if (jugador.conectado) {
            logServidor("  " + jugador.nombre + ": " + std::to_string(jugador.puntos) + " puntos");
        } else {
            logServidor("  " + jugador.nombre + ": eliminado");
        }
    }
    actualizarListaJugadores();
}

// Si queda un solo jugador conectado, ese jugador gana automaticamente.
bool ganarPorSerUnicoJugador() {
    Jugador* ganador = NULL;

    for (Jugador& jugador : jugadores) {
        if (jugador.conectado) {
            ganador = &jugador;
            break;
        }
    }

    if (ganador == NULL) return false;

    enviarATodos("END|Ganador: " + ganador->nombre +
                 " porque es el unico jugador conectado.");
    logServidor("========================================");
    logServidor("GANADOR POR DESCONEXION DE LOS DEMAS");
    logServidor("GANADOR: " + ganador->nombre);
    mostrarTablaEnServidor();
    logServidor("========================================");
    estadoServidor("Ganador: " + ganador->nombre);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    reiniciarPuntajes();
    return true;
}

// Termina la partida si ya no hay rivales suficientes para seguir jugando.
bool terminarSiQuedaUnSoloJugador() {
    if (contarJugadoresActivos() == 1) {
        ganarPorSerUnicoJugador();
        servidorActivo = false;
        return true;
    }

    return false;
}

// Pregunta solo a los jugadores empatados si aceptan jugar revancha.
bool solicitarRevanchaAJugadores(const std::vector<int>& indicesEmpatados) {
    int empatadosActivos = 0;
    std::vector<bool> esEmpatado(jugadores.size(), false);

    for (int indice : indicesEmpatados) {
        if (indice >= 0 && indice < (int)jugadores.size() && jugadores[indice].conectado) {
            esEmpatado[indice] = true;
            empatadosActivos++;
        }
    }

    if (empatadosActivos < 2) {
        logServidor("No hay suficientes jugadores empatados para jugar revancha.");
        ganarPorSerUnicoJugador();
        return false;
    }

    for (size_t i = 0; i < jugadores.size(); i++) {
        if (!jugadores[i].conectado) continue;

        if (esEmpatado[i]) {
            enviarLinea(jugadores[i].socket,
                        "REMATCH_REQUEST|Estas empatado. Quieres jugar la revancha?");
        } else {
            enviarLinea(jugadores[i].socket,
                        "END|No participas en la revancha porque no quedaste empatado.");
            logServidor(jugadores[i].nombre + " no esta empatado y queda fuera de la revancha.");
            jugadores[i].conectado = false;
            closesocket(jugadores[i].socket);
        }
    }

    logServidor("Solicitando revancha solo a los jugadores empatados...");
    estadoServidor("Esperando votos de los empatados...");
    actualizarListaJugadores();

    std::vector<bool> respondio(jugadores.size(), false);
    std::vector<bool> acepto(jugadores.size(), false);
    auto fin = std::chrono::steady_clock::now() + std::chrono::seconds(30);

    while (std::chrono::steady_clock::now() < fin) {
        bool faltanVotos = false;
        fd_set lectura;
        FD_ZERO(&lectura);

        for (size_t i = 0; i < jugadores.size(); i++) {
            if (jugadores[i].conectado && esEmpatado[i] && !respondio[i]) {
                FD_SET(jugadores[i].socket, &lectura);
                faltanVotos = true;
            }
        }

        if (!faltanVotos) break;

        timeval tiempo;
        tiempo.tv_sec = 1;
        tiempo.tv_usec = 0;

        int listo = select(0, &lectura, NULL, NULL, &tiempo);
        if (listo <= 0) continue;

        for (size_t i = 0; i < jugadores.size(); i++) {
            if (jugadores[i].conectado && esEmpatado[i] && !respondio[i] &&
                FD_ISSET(jugadores[i].socket, &lectura)) {
                std::string linea;
                if (!recibirLinea(jugadores[i], linea)) {
                    respondio[i] = true;
                    if (contarJugadoresActivos() == 1) {
                        ganarPorSerUnicoJugador();
                        return false;
                    }
                    continue;
                }

                if (linea == "REMATCH|YES") {
                    respondio[i] = true;
                    acepto[i] = true;
                    logServidor(jugadores[i].nombre + " acepto la revancha.");
                } else if (linea == "REMATCH|NO") {
                    respondio[i] = true;
                    acepto[i] = false;
                    logServidor(jugadores[i].nombre + " rechazo la revancha.");
                }
            }
        }
    }

    int aceptaron = 0;
    for (size_t i = 0; i < jugadores.size(); i++) {
        if (jugadores[i].conectado && esEmpatado[i] && respondio[i] && acepto[i]) {
            aceptaron++;
        }
    }

    for (size_t i = 0; i < jugadores.size(); i++) {
        if (jugadores[i].conectado && esEmpatado[i] && (!respondio[i] || !acepto[i])) {
            enviarLinea(jugadores[i].socket,
                        "END|No participas en la revancha porque rechazaste o no respondiste.");
            logServidor(jugadores[i].nombre + " queda fuera de la revancha.");
            jugadores[i].conectado = false;
            closesocket(jugadores[i].socket);
        }
    }

    actualizarListaJugadores();

    if (aceptaron == 0) {
        logServidor("Nadie acepto la revancha.");
        estadoServidor("Empate final. Sin revancha.");
        return false;
    }

    if (aceptaron == 1) {
        logServidor("Solo un jugador acepto la revancha.");
        ganarPorSerUnicoJugador();
        return false;
    }

    for (Jugador& jugador : jugadores) {
        if (jugador.conectado) {
            jugador.puntos = 0;
        }
    }

    logServidor("La revancha se jugara solo con los empatados que aceptaron. Puntajes reiniciados.");
    enviarATodos("INFO|Revancha aceptada. Solo juegan los empatados que aceptaron. Puntajes reiniciados.");
    enviarATodos("INFO|El servidor cargara las preguntas configuradas para la revancha.");
    enviarATodos(tablaPosiciones());
    estadoServidor("Revancha iniciada.");
    return true;
}

// Muestra las IP que pueden usar los clientes para conectarse.
void mostrarDatosConexion() {
    char nombreEquipo[256];

    logServidor("Puerto del servidor: 8080");
    logServidor("IP para la misma PC: 127.0.0.1");

    if (gethostname(nombreEquipo, sizeof(nombreEquipo)) == 0) {
        hostent* host = gethostbyname(nombreEquipo);
        if (host != NULL) {
            logServidor("IP posibles para clientes de la misma red:");
            for (int i = 0; host->h_addr_list[i] != NULL; i++) {
                in_addr direccion;
                memcpy(&direccion, host->h_addr_list[i], sizeof(in_addr));
                logServidor("  " + std::string(inet_ntoa(direccion)));
            }
        }
    }

    logServidor("Si otro dispositivo no conecta, permite el puerto 8080 en Firewall.");
}

// Acepta clientes hasta llegar a la cantidad elegida en la interfaz.
void registrarJugadores(SOCKET servidor, int cantidadJugadores) {
    logServidor("Esperando " + std::to_string(cantidadJugadores) + " jugadores...");
    estadoServidor("Esperando jugadores...");

    while (servidorActivo && (int)jugadores.size() < cantidadJugadores) {
        SOCKET cliente = accept(servidor, NULL, NULL);
        if (cliente == INVALID_SOCKET) {
            logServidor("Error al aceptar cliente.");
            continue;
        }

        Jugador nuevo;
        nuevo.socket = cliente;

        enviarLinea(cliente, "INFO|Conectado. Escribe tu nombre y pulsa Registrar.");

        std::string linea;
        if (recibirLinea(nuevo, linea) && linea.rfind("NAME|", 0) == 0) {
            nuevo.nombre = linea.substr(5);
            if (nuevo.nombre.empty()) nuevo.nombre = "Jugador";

            jugadores.push_back(nuevo);
            actualizarListaJugadores();
            logServidor("Jugador registrado: " + jugadores.back().nombre +
                        " (" + std::to_string(jugadores.size()) + "/" +
                        std::to_string(cantidadJugadores) + ")");

            enviarLinea(cliente, "INFO|Registrado. Esperando a los demas jugadores.");
            enviarATodos("INFO|Jugadores conectados: " + std::to_string(jugadores.size()) +
                         "/" + std::to_string(cantidadJugadores));
        } else {
            closesocket(cliente);
        }
    }
}

// Controla toda la partida: preguntas, buzzer, respuestas, puntajes y ganador.
bool jugarPartida(const std::vector<Pregunta>& preguntas, bool esRevancha) {
    if (esRevancha) {
        enviarATodos("START|Comienza la revancha.");
        estadoServidor("Revancha iniciada.");
        logServidor("Comienza revancha con " + std::to_string(preguntas.size()) + " preguntas.");
    } else {
        enviarATodos("START|Comienza la partida.");
        estadoServidor("Partida iniciada.");
    }

    for (size_t ronda = 0; servidorActivo && ronda < preguntas.size(); ronda++) {
        if (contarJugadoresActivos() == 0) {
            finalizarServidor("no quedan jugadores conectados");
            return false;
        }

        if (terminarSiQuedaUnSoloJugador()) {
            return false;
        }

        const Pregunta& pregunta = preguntas[ronda];

        for (int cuenta = 3; servidorActivo && cuenta >= 1; cuenta--) {
            enviarATodos("COUNTDOWN|" + std::to_string(cuenta));
            logServidor("La pregunta " + std::to_string(ronda + 1) +
                        " inicia en " + std::to_string(cuenta) + "...");
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }

        logServidor("Ronda " + std::to_string(ronda + 1) + ": " + pregunta.texto);
        estadoServidor("Ronda " + std::to_string(ronda + 1) + " de " +
                       std::to_string(preguntas.size()));

        enviarATodos("QUESTION|" + std::to_string(ronda + 1) + "|" +
                     std::to_string(preguntas.size()) + "|15|" + pregunta.texto);

        int tiempoBuzzerMs = -1;
        int ganadorBuzzer = esperarBuzzer(15, tiempoBuzzerMs);
        if (terminarSiQuedaUnSoloJugador()) {
            return false;
        }

        if (ganadorBuzzer == -1) {
            enviarATodos("RESULT|Nadie respondio: ningun jugador presiono el buzzer. Ronda anulada.");
            enviarATodos(tablaPosiciones());
            logServidor("Nadie respondio: ningun jugador presiono el buzzer.");
            mostrarTablaEnServidor();
            std::this_thread::sleep_for(std::chrono::seconds(3));
            continue;
        }

        std::string nombre = jugadores[ganadorBuzzer].nombre;
        std::string tiempoTexto = formatearSegundos(tiempoBuzzerMs) + " segundos";
        logServidor("Buzzer ganador: " + nombre + " en " + tiempoTexto);
        enviarATodos("LOCKED|" + nombre + " presiono primero en " + tiempoTexto + ".");
        enviarLinea(jugadores[ganadorBuzzer].socket, "TURN|20|Responde ahora.");

        std::string lineaRespuesta;
        bool respondio = esperarMensaje(ganadorBuzzer, 20, lineaRespuesta);

        if (!jugadores[ganadorBuzzer].conectado) {
            enviarATodos("RESULT|" + nombre + " se desconecto antes de responder. Queda eliminado.");
            logServidor(nombre + " se desconecto antes de responder. Eliminado.");
        } else if (!respondio || lineaRespuesta.rfind("ANSWER|", 0) != 0) {
            enviarATodos("RESULT|" + nombre + " no respondio a tiempo. No suma ni pierde puntos.");
            logServidor(nombre + " no respondio a tiempo. 0 puntos.");
        } else {
            std::string respuesta = limpiar(lineaRespuesta.substr(7));

            if (respuesta == limpiar(pregunta.respuesta)) {
                jugadores[ganadorBuzzer].puntos += 10;
                enviarATodos("RESULT|" + nombre + " respondio correctamente. Gana 10 puntos.");
                logServidor(nombre + " respondio correctamente. +10 puntos.");
            } else {
                jugadores[ganadorBuzzer].puntos -= 5;
                enviarATodos("RESULT|" + nombre + " respondio mal. Respuesta correcta: " +
                             pregunta.respuesta + ". Pierde 5 puntos.");
                logServidor(nombre + " respondio mal. Respuesta correcta: " + pregunta.respuesta);
            }
        }

        enviarATodos(tablaPosiciones());
        mostrarTablaEnServidor();

        if (terminarSiQuedaUnSoloJugador()) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::seconds(3));
    }

    if (contarJugadoresActivos() == 0) {
        finalizarServidor("no quedan jugadores conectados");
        return false;
    }

    int mejorPuntaje = -999999;
    std::vector<int> indicesGanadores;

    for (int i = 0; i < (int)jugadores.size(); i++) {
        Jugador& jugador = jugadores[i];
        if (!jugador.conectado) continue;

        if (jugador.puntos > mejorPuntaje) {
            mejorPuntaje = jugador.puntos;
            indicesGanadores.clear();
            indicesGanadores.push_back(i);
        } else if (jugador.puntos == mejorPuntaje) {
            indicesGanadores.push_back(i);
        }
    }

    if (indicesGanadores.size() > 1) {
        std::string nombresEmpatados;
        for (size_t i = 0; i < indicesGanadores.size(); i++) {
            if (i > 0) nombresEmpatados += ", ";
            nombresEmpatados += jugadores[indicesGanadores[i]].nombre;
        }

        enviarATodos("END|Empate entre: " + nombresEmpatados +
                     " con " + std::to_string(mejorPuntaje) + " puntos.");

        logServidor("========================================");
        logServidor("PARTIDA FINALIZADA CON EMPATE");
        logServidor("EMPATE ENTRE: " + nombresEmpatados +
                    " con " + std::to_string(mejorPuntaje) + " puntos");
        mostrarTablaEnServidor();
        logServidor("========================================");
        estadoServidor("Empate. Esperando decision de revancha.");

        if (solicitarRevanchaAJugadores(indicesGanadores)) {
            return true;
        }

        std::this_thread::sleep_for(std::chrono::seconds(3));
        reiniciarPuntajes();
        return false;
    }

    Jugador* ganador = &jugadores[indicesGanadores[0]];

    enviarATodos("END|Ganador: " + ganador->nombre + " con " +
                 std::to_string(ganador->puntos) + " puntos.");

    logServidor("========================================");
    logServidor("PARTIDA FINALIZADA");
    logServidor("GANADOR: " + ganador->nombre + " con " +
                std::to_string(ganador->puntos) + " puntos");
    mostrarTablaEnServidor();
    logServidor("========================================");
    estadoServidor("Ganador: " + ganador->nombre);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    reiniciarPuntajes();
    return false;
}

// Hilo principal del servidor: inicia WinSock, abre el puerto y ejecuta partidas.
void servidorPrincipal() {
    servidorActivo = true;
    jugadores.clear();

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        logServidor("No se pudo iniciar WinSock.");
        return;
    }

    socketServidor = socket(AF_INET, SOCK_STREAM, 0);
    if (socketServidor == INVALID_SOCKET) {
        logServidor("No se pudo crear el socket servidor.");
        WSACleanup();
        return;
    }

    sockaddr_in direccion;
    direccion.sin_family = AF_INET;
    direccion.sin_port = htons(8080);
    direccion.sin_addr.s_addr = INADDR_ANY;

    if (bind(socketServidor, (sockaddr*)&direccion, sizeof(direccion)) == SOCKET_ERROR) {
        logServidor("No se pudo usar el puerto 8080.");
        closesocket(socketServidor);
        WSACleanup();
        return;
    }

    int cantidadJugadores = cantidadJugadoresConfigurada;
    listen(socketServidor, cantidadJugadores);

    mostrarDatosConexion();
    registrarJugadores(socketServidor, cantidadJugadores);
    if (servidorActivo && (int)jugadores.size() == cantidadJugadores) {
        std::vector<Pregunta> preguntasActuales = preguntasBase();
        bool esRevancha = false;

        while (servidorActivo && jugarPartida(preguntasActuales, esRevancha)) {
            preguntasActuales = leerPreguntasRevancha();
            if (preguntasActuales.empty()) {
                enviarATodos("END|No se inicio la revancha porque no hay preguntas agregadas.");
                logServidor("No se inicio la revancha: no hay preguntas agregadas.");
                estadoServidor("Revancha sin preguntas.");
                reiniciarPuntajes();
                break;
            }
            esRevancha = true;
        }
    }

    for (Jugador& jugador : jugadores) {
        if (jugador.conectado) {
            closesocket(jugador.socket);
        }
    }

    if (socketServidor != INVALID_SOCKET) {
        closesocket(socketServidor);
        socketServidor = INVALID_SOCKET;
    }
    EnableWindow(hIniciar, TRUE);
    EnableWindow(hFinalizar, FALSE);
    EnableWindow(hCantidadJugadores, TRUE);
    EnableWindow(hCantidadRevancha, TRUE);
    EnableWindow(hPreguntasRevancha, TRUE);
    EnableWindow(hPreguntaRevancha, TRUE);
    EnableWindow(hRespuestaRevancha, TRUE);
    EnableWindow(hAgregarPreguntaRevancha, TRUE);
    WSACleanup();
}

// Procedimiento de ventana: maneja botones, colores y mensajes de la interfaz.
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            hEstado = CreateWindowA("STATIC", "Servidor detenido",
                                    WS_VISIBLE | WS_CHILD,
                                    20, 15, 280, 25, hwnd, (HMENU)ID_ESTADO, NULL, NULL);

            CreateWindowA("STATIC", "Jugadores:", WS_VISIBLE | WS_CHILD,
                          320, 15, 75, 25, hwnd, NULL, NULL, NULL);

            hCantidadJugadores = CreateWindowA("EDIT", "2",
                                               WS_VISIBLE | WS_CHILD | WS_BORDER | ES_NUMBER,
                                               395, 12, 55, 28, hwnd,
                                               (HMENU)ID_CANTIDAD_JUGADORES, NULL, NULL);

            hIniciar = CreateWindowA("BUTTON", "Iniciar servidor",
                                     WS_VISIBLE | WS_CHILD,
                                     470, 12, 135, 30, hwnd, (HMENU)ID_INICIAR, NULL, NULL);

            hFinalizar = CreateWindowA("BUTTON", "Finalizar servidor",
                                       WS_VISIBLE | WS_CHILD,
                                       615, 12, 145, 30, hwnd, (HMENU)ID_FINALIZAR, NULL, NULL);

            CreateWindowA("STATIC", "Preguntas revancha:", WS_VISIBLE | WS_CHILD,
                          790, 15, 135, 25, hwnd, NULL, NULL, NULL);

            hCantidadRevancha = CreateWindowA("EDIT", "3",
                                              WS_VISIBLE | WS_CHILD | WS_BORDER | ES_NUMBER,
                                              930, 12, 45, 28, hwnd,
                                              (HMENU)ID_CANTIDAD_REVANCHA, NULL, NULL);

            CreateWindowA("STATIC", "Ingrese su pregunta:", WS_VISIBLE | WS_CHILD,
                          20, 55, 135, 22, hwnd, NULL, NULL, NULL);

            hPreguntaRevancha = CreateWindowA("EDIT", "",
                                              WS_VISIBLE | WS_CHILD | WS_BORDER,
                                              155, 52, 820, 27, hwnd,
                                              (HMENU)ID_PREGUNTA_REVANCHA, NULL, NULL);

            CreateWindowA("STATIC", "Ingrese su respuesta:", WS_VISIBLE | WS_CHILD,
                          20, 88, 145, 22, hwnd, NULL, NULL, NULL);

            hRespuestaRevancha = CreateWindowA("EDIT", "",
                                               WS_VISIBLE | WS_CHILD | WS_BORDER,
                                               165, 85, 250, 27, hwnd,
                                               (HMENU)ID_RESPUESTA_REVANCHA, NULL, NULL);

            hAgregarPreguntaRevancha = CreateWindowA("BUTTON", "Agregar",
                                                     WS_VISIBLE | WS_CHILD,
                                                     430, 84, 90, 29, hwnd,
                                                     (HMENU)ID_AGREGAR_PREGUNTA_REVANCHA, NULL, NULL);

            CreateWindowA("STATIC", "Preguntas agregadas:", WS_VISIBLE | WS_CHILD,
                          745, 118, 250, 22, hwnd, NULL, NULL, NULL);

            hPreguntasRevancha = CreateWindowA(
                "EDIT",
                "",
                WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL |
                ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                745, 143, 250, 307, hwnd, (HMENU)ID_PREGUNTAS_REVANCHA, NULL, NULL);

            hLog = CreateWindowA("EDIT", "",
                                 WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL |
                                 ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                                 20, 143, 460, 307, hwnd, (HMENU)ID_LOG, NULL, NULL);

            hListaJugadores = CreateWindowA("EDIT", "",
                                            WS_VISIBLE | WS_CHILD | WS_BORDER |
                                            ES_MULTILINE | ES_READONLY | WS_VSCROLL,
                                            495, 143, 235, 307, hwnd,
                                            (HMENU)ID_LISTA_JUGADORES, NULL, NULL);
            actualizarListaJugadores();
            EnableWindow(hFinalizar, FALSE);
            break;

        case WM_COMMAND:
            if (LOWORD(wp) == ID_INICIAR) {
                char textoCantidad[16];
                GetWindowTextA(hCantidadJugadores, textoCantidad, sizeof(textoCantidad));
                int cantidadElegida = atoi(textoCantidad);

                if (cantidadElegida < 2 || cantidadElegida > 20) {
                    MessageBoxA(hwnd,
                                "La cantidad de jugadores debe estar entre 2 y 20.",
                                "Cantidad invalida",
                                MB_OK | MB_ICONWARNING);
                    break;
                }

                cantidadJugadoresConfigurada = cantidadElegida;
                EnableWindow(hIniciar, FALSE);
                EnableWindow(hFinalizar, TRUE);
                EnableWindow(hCantidadJugadores, FALSE);
                EnableWindow(hCantidadRevancha, FALSE);
                EnableWindow(hPreguntasRevancha, FALSE);
                EnableWindow(hPreguntaRevancha, FALSE);
                EnableWindow(hRespuestaRevancha, FALSE);
                EnableWindow(hAgregarPreguntaRevancha, FALSE);
                estadoServidor("Servidor iniciado.");
                logServidor("Iniciando servidor para " +
                            std::to_string(cantidadJugadoresConfigurada) + " jugadores...");
                std::thread(servidorPrincipal).detach();
            }

            if (LOWORD(wp) == ID_AGREGAR_PREGUNTA_REVANCHA) {
                agregarPreguntaRevanchaDesdeCampos(hwnd);
            }

            if (LOWORD(wp) == ID_FINALIZAR) {
                finalizarServidor("finalizado manualmente por el servidor");
            }
            break;

        case WM_LOG_SERVIDOR: {
            std::string* texto = (std::string*)lp;
            agregarLog(hLog, *texto);
            delete texto;
            break;
        }

        case WM_ESTADO_SERVIDOR: {
            std::string* texto = (std::string*)lp;
            SetWindowTextA(hEstado, texto->c_str());
            delete texto;
            break;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(245, 250, 255));
            SetBkColor(hdc, RGB(18, 32, 47));
            return (LRESULT)brochaFondo;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(20, 35, 50));
            SetBkColor(hdc, RGB(235, 245, 255));
            return (LRESULT)brochaPanel;
        }

        case WM_DESTROY:
            finalizarServidor("ventana cerrada");
            PostQuitMessage(0);
            break;
    }

    return DefWindowProc(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    WNDCLASSA wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "QuizServidorClass";
    wc.hbrBackground = brochaFondo;
    RegisterClassA(&wc);

    hVentana = CreateWindowA("QuizServidorClass", "Servidor Quiz Multijugador",
                             WS_VISIBLE | WS_OVERLAPPEDWINDOW,
                             220, 100, 1040, 520, NULL, NULL, hInst, NULL);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return 0;
}
