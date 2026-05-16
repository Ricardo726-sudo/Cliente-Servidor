
#include <winsock2.h>
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>

#pragma comment(lib, "ws2_32.lib")

// Identificadores de controles de la interfaz grafica del cliente.
#define ID_NOMBRE 101
#define ID_REGISTRAR 102
#define ID_BUZZER 103
#define ID_RESPUESTA 104
#define ID_ENVIAR_RESPUESTA 105
#define ID_TIMER_JUEGO 106
#define ID_IP_SERVIDOR 107
#define ID_CONECTAR 108
#define ID_DESCONECTAR 109
#define WM_SOCKET_MSG (WM_APP + 1)

// Variables globales de la interfaz y del socket.
HWND hVentana, hIPServidor, hConectar, hDesconectar, hNombre, hRegistrar, hPregunta, hEstado, hTiempo;
HWND hRespuesta, hEnviarRespuesta, hBuzzer, hPuntos;
SOCKET sock = INVALID_SOCKET;
bool conectado = false;
bool turnoParaResponder = false;
int segundosRestantes = 0;
std::string acumulado;
HBRUSH brochaFondoCliente = CreateSolidBrush(RGB(28, 43, 58));
HBRUSH brochaPanelCliente = CreateSolidBrush(RGB(240, 248, 255));

void hiloEscucha(HWND hwnd);
void detenerTemporizador(const char* texto);

// Envia un mensaje al servidor usando el protocolo terminado en salto de linea.
void enviarLinea(const std::string& mensaje) {
    if (!conectado) return;

    std::string paquete = mensaje + "\n";
    send(sock, paquete.c_str(), (int)paquete.size(), 0);
}

// Bloquea los controles del juego cuando termina la ronda o se corta la conexion.
void bloquearControlesJuego() {
    EnableWindow(hNombre, FALSE);
    EnableWindow(hRegistrar, FALSE);
    EnableWindow(hBuzzer, FALSE);
    EnableWindow(hRespuesta, FALSE);
    EnableWindow(hEnviarRespuesta, FALSE);
    turnoParaResponder = false;
    detenerTemporizador("Desconectado");
}

// Cierra la conexion y, si corresponde, avisa al servidor.
void desconectarDelServidor(bool avisarServidor) {
    if (conectado && avisarServidor) {
        enviarLinea("DISCONNECT");
    }

    conectado = false;

    if (sock != INVALID_SOCKET) {
        closesocket(sock);
        sock = INVALID_SOCKET;
    }

    bloquearControlesJuego();
    EnableWindow(hIPServidor, TRUE);
    EnableWindow(hConectar, TRUE);
    EnableWindow(hDesconectar, FALSE);
    SetWindowTextA(hEstado, "Te desconectaste del servidor.");
    SetWindowTextA(hPregunta, "Desconectado. Puedes volver a conectarte.");
}

// Publica en la ventana principal un mensaje recibido por el hilo de escucha.
void publicarMensaje(HWND hwnd, const std::string& mensaje) {
    std::string* copia = new std::string(mensaje);
    PostMessage(hwnd, WM_SOCKET_MSG, 0, (LPARAM)copia);
}

// Conecta el cliente a la IP escrita por el usuario.
void conectarConServidor(HWND hwnd) {
    if (conectado) {
        MessageBoxA(hwnd, "Ya estas conectado al servidor.", "Aviso", MB_OK);
        return;
    }

    char ip[64];
    GetWindowTextA(hIPServidor, ip, sizeof(ip));

    if (std::strlen(ip) == 0) {
        MessageBoxA(hwnd, "Escribe la IP del servidor. Ejemplo: 127.0.0.1 o 192.168.1.34",
                    "Falta IP", MB_OK | MB_ICONWARNING);
        return;
    }

    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == INVALID_SOCKET) {
        MessageBoxA(hwnd, "No se pudo crear el socket del cliente.", "Error", MB_OK | MB_ICONERROR);
        return;
    }

    sockaddr_in servidor;
    servidor.sin_family = AF_INET;
    servidor.sin_port = htons(8080);
    servidor.sin_addr.s_addr = inet_addr(ip);

    if (servidor.sin_addr.s_addr == INADDR_NONE) {
        closesocket(sock);
        sock = INVALID_SOCKET;
        MessageBoxA(hwnd, "La IP escrita no es valida.", "Error", MB_OK | MB_ICONERROR);
        return;
    }

    SetWindowTextA(hEstado, "Conectando...");

    if (connect(sock, (sockaddr*)&servidor, sizeof(servidor)) == 0) {
        conectado = true;
        SetWindowTextA(hEstado, "Conectado. Registra tu nombre.");
        SetWindowTextA(hPregunta, "Conectado. Esperando registro.");
        SetWindowTextA(hTiempo, "Esperando inicio");
        SetWindowTextA(hRespuesta, "");
        SendMessageA(hPuntos, LB_RESETCONTENT, 0, 0);
        SendMessageA(hPuntos, LB_ADDSTRING, 0, (LPARAM)"Ranking:");
        EnableWindow(hIPServidor, FALSE);
        EnableWindow(hConectar, FALSE);
        EnableWindow(hDesconectar, TRUE);
        EnableWindow(hNombre, TRUE);
        EnableWindow(hRegistrar, TRUE);
        std::thread(hiloEscucha, hwnd).detach();
    } else {
        closesocket(sock);
        sock = INVALID_SOCKET;
        SetWindowTextA(hEstado, "No se pudo conectar con el servidor.");
        MessageBoxA(hwnd, "Verifica que el servidor este abierto, que la IP sea correcta y que el firewall permita el puerto 8080.",
                    "Conexion fallida", MB_OK | MB_ICONERROR);
    }
}

// Habilita o bloquea los controles de buzzer/respuesta segun el estado de la ronda.
void habilitarRonda(bool habilitar) {
    EnableWindow(hBuzzer, habilitar ? TRUE : FALSE);
    InvalidateRect(hBuzzer, NULL, TRUE);
    EnableWindow(hRespuesta, FALSE);
    EnableWindow(hEnviarRespuesta, FALSE);
    turnoParaResponder = false;
}

// Actualiza el texto del contador visible.
void mostrarTiempo() {
    std::string texto = "Tiempo: " + std::to_string(segundosRestantes) + " segundos";
    SetWindowTextA(hTiempo, texto.c_str());
}

// Inicia el contador visual del buzzer o del turno de respuesta.
void iniciarTemporizador(int segundos) {
    segundosRestantes = segundos;
    mostrarTiempo();
    SetTimer(hVentana, ID_TIMER_JUEGO, 1000, NULL);
}

// Detiene el contador visual.
void detenerTemporizador(const char* texto) {
    KillTimer(hVentana, ID_TIMER_JUEGO);
    SetWindowTextA(hTiempo, texto);
}

// Mueve el boton BUZZER a izquierda, centro o derecha para que no quede siempre fijo.
void moverBuzzerAleatorio() {
    int posiciones[] = {70, 200, 340};
    int indice = rand() % 3;
    MoveWindow(hBuzzer, posiciones[indice], 213, 120, 40, TRUE);
}

// Interpreta los mensajes enviados por el servidor y actualiza la interfaz.
void procesarMensajeServidor(const std::string& mensaje) {
    if (mensaje.rfind("INFO|", 0) == 0) {
        SetWindowTextA(hEstado, mensaje.substr(5).c_str());
    } else if (mensaje.rfind("START|", 0) == 0) {
        SetWindowTextA(hEstado, mensaje.substr(6).c_str());
    } else if (mensaje.rfind("COUNTDOWN|", 0) == 0) {
        std::string cuenta = mensaje.substr(10);
        SetWindowTextA(hPregunta, ("La pregunta inicia en " + cuenta + "...").c_str());
        SetWindowTextA(hEstado, "Preparate.");
        SetWindowTextA(hTiempo, "Esperando pregunta");
        EnableWindow(hBuzzer, FALSE);
        EnableWindow(hRespuesta, FALSE);
        EnableWindow(hEnviarRespuesta, FALSE);
        turnoParaResponder = false;
    } else if (mensaje.rfind("QUESTION|", 0) == 0) {
        size_t p1 = mensaje.find('|', 9);
        size_t p2 = mensaje.find('|', p1 + 1);
        size_t p3 = mensaje.find('|', p2 + 1);

        if (p1 != std::string::npos && p2 != std::string::npos && p3 != std::string::npos) {
            std::string ronda = mensaje.substr(9, p1 - 9);
            std::string total = mensaje.substr(p1 + 1, p2 - p1 - 1);
            int segundos = std::stoi(mensaje.substr(p2 + 1, p3 - p2 - 1));
            std::string pregunta = mensaje.substr(p3 + 1);

            std::string texto = "Pregunta " + ronda + "/" + total + ": " + pregunta;
            SetWindowTextA(hPregunta, texto.c_str());
            SetWindowTextA(hEstado, "Pulsa BUZZER si sabes la respuesta.");
            SetWindowTextA(hRespuesta, "");
            moverBuzzerAleatorio();
            habilitarRonda(true);
            iniciarTemporizador(segundos);
        }
    } else if (mensaje.rfind("LOCKED|", 0) == 0) {
        SetWindowTextA(hEstado, mensaje.substr(7).c_str());
        EnableWindow(hBuzzer, FALSE);
        detenerTemporizador("Buzzer cerrado");
    } else if (mensaje.rfind("TURN|", 0) == 0) {
        size_t p1 = mensaje.find('|', 5);
        int segundos = 20;
        if (p1 != std::string::npos) {
            segundos = std::stoi(mensaje.substr(5, p1 - 5));
        }

        SetWindowTextA(hEstado, "Te toca responder.");
        EnableWindow(hRespuesta, TRUE);
        EnableWindow(hEnviarRespuesta, TRUE);
        turnoParaResponder = true;
        iniciarTemporizador(segundos);
        SetFocus(hRespuesta);
    } else if (mensaje.rfind("RESULT|", 0) == 0) {
        std::string resultado = mensaje.substr(7);
        SetWindowTextA(hPregunta, resultado.c_str());
        SetWindowTextA(hEstado, resultado.c_str());
        detenerTemporizador("Ronda terminada");
        habilitarRonda(false);
    } else if (mensaje.rfind("SCORES|", 0) == 0) {
        SendMessageA(hPuntos, LB_RESETCONTENT, 0, 0);
        SendMessageA(hPuntos, LB_ADDSTRING, 0, (LPARAM)"Ranking:");

        std::string datos = mensaje.substr(7);
        size_t inicio = 0;

        while (inicio <= datos.size()) {
            size_t separador = datos.find(';', inicio);
            std::string jugador = datos.substr(inicio, separador - inicio);

            if (!jugador.empty()) {
                SendMessageA(hPuntos, LB_ADDSTRING, 0, (LPARAM)jugador.c_str());
            }

            if (separador == std::string::npos) break;
            inicio = separador + 1;
        }
    } else if (mensaje.rfind("END|", 0) == 0) {
        SetWindowTextA(hPregunta, "Partida finalizada.");
        SetWindowTextA(hEstado, mensaje.substr(4).c_str());
        detenerTemporizador("Fin");
        habilitarRonda(false);
    } else if (mensaje.rfind("REMATCH_REQUEST|", 0) == 0) {
        detenerTemporizador("Esperando revancha");
        habilitarRonda(false);

        int opcion = MessageBoxA(hVentana,
                                 mensaje.substr(16).c_str(),
                                 "Revancha",
                                 MB_YESNO | MB_ICONQUESTION);

        if (opcion == IDYES) {
            enviarLinea("REMATCH|YES");
            SetWindowTextA(hEstado, "Aceptaste la revancha. Esperando a los demas jugadores...");
        } else {
            enviarLinea("REMATCH|NO");
            SetWindowTextA(hEstado, "Rechazaste la revancha.");
        }
    }
}

// Hilo secundario: escucha mensajes del servidor sin congelar la ventana.
void hiloEscucha(HWND hwnd) {
    char buffer[512];

    while (conectado) {
        int bytes = recv(sock, buffer, sizeof(buffer) - 1, 0);
        if (bytes <= 0) {
            conectado = false;
            publicarMensaje(hwnd, "INFO|Se perdio la conexion con el servidor.");
            break;
        }

        buffer[bytes] = '\0';
        acumulado += buffer;

        size_t pos;
        while ((pos = acumulado.find('\n')) != std::string::npos) {
            std::string linea = acumulado.substr(0, pos);
            if (!linea.empty() && linea.back() == '\r') linea.pop_back();
            acumulado.erase(0, pos + 1);
            publicarMensaje(hwnd, linea);
        }
    }
}

// Procedimiento de ventana: botones, temporizador, mensajes y colores.
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE:
            CreateWindowA("STATIC", "IP servidor:", WS_VISIBLE | WS_CHILD,
                          20, 20, 70, 22, hwnd, NULL, NULL, NULL);

            hIPServidor = CreateWindowA("EDIT", "127.0.0.1", WS_VISIBLE | WS_CHILD | WS_BORDER,
                                        95, 18, 170, 25, hwnd, (HMENU)ID_IP_SERVIDOR, NULL, NULL);

            hConectar = CreateWindowA("BUTTON", "Conectar", WS_VISIBLE | WS_CHILD,
                                      280, 18, 100, 27, hwnd, (HMENU)ID_CONECTAR, NULL, NULL);

            hDesconectar = CreateWindowA("BUTTON", "Desconectar", WS_VISIBLE | WS_CHILD,
                                         390, 18, 120, 27, hwnd, (HMENU)ID_DESCONECTAR, NULL, NULL);

            CreateWindowA("STATIC", "Nombre:", WS_VISIBLE | WS_CHILD,
                          20, 55, 70, 22, hwnd, NULL, NULL, NULL);

            hNombre = CreateWindowA("EDIT", "", WS_VISIBLE | WS_CHILD | WS_BORDER,
                                    95, 53, 170, 25, hwnd, (HMENU)ID_NOMBRE, NULL, NULL);

            hRegistrar = CreateWindowA("BUTTON", "Registrar", WS_VISIBLE | WS_CHILD,
                                       280, 53, 100, 27, hwnd, (HMENU)ID_REGISTRAR, NULL, NULL);

            hPregunta = CreateWindowA("STATIC", "Escribe la IP del servidor y pulsa Conectar.",
                                      WS_VISIBLE | WS_CHILD | SS_CENTER | SS_NOPREFIX,
                                      20, 95, 500, 55, hwnd, NULL, NULL, NULL);

            hEstado = CreateWindowA("STATIC", "", WS_VISIBLE | WS_CHILD | SS_CENTER,
                                    20, 155, 500, 35, hwnd, NULL, NULL, NULL);

            hTiempo = CreateWindowA("STATIC", "Tiempo: --",
                                    WS_VISIBLE | WS_CHILD | SS_CENTER,
                                    20, 185, 500, 20, hwnd, NULL, NULL, NULL);

            hBuzzer = CreateWindowA("BUTTON", "BUZZER", WS_VISIBLE | WS_CHILD | BS_OWNERDRAW,
                                    200, 213, 120, 40, hwnd, (HMENU)ID_BUZZER, NULL, NULL);

            hRespuesta = CreateWindowA("EDIT", "", WS_VISIBLE | WS_CHILD | WS_BORDER,
                                       20, 270, 345, 26, hwnd, (HMENU)ID_RESPUESTA, NULL, NULL);

            hEnviarRespuesta = CreateWindowA("BUTTON", "Enviar respuesta", WS_VISIBLE | WS_CHILD,
                                             375, 269, 135, 28, hwnd, (HMENU)ID_ENVIAR_RESPUESTA, NULL, NULL);

            hPuntos = CreateWindowA("LISTBOX", "",
                                    WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL |
                                    LBS_NOINTEGRALHEIGHT,
                                    20, 310, 500, 150, hwnd, NULL, NULL, NULL);
            SendMessageA(hPuntos, LB_ADDSTRING, 0, (LPARAM)"Ranking:");

            EnableWindow(hDesconectar, FALSE);
            EnableWindow(hNombre, FALSE);
            EnableWindow(hRegistrar, FALSE);
            EnableWindow(hBuzzer, FALSE);
            EnableWindow(hRespuesta, FALSE);
            EnableWindow(hEnviarRespuesta, FALSE);
            break;

        case WM_COMMAND:
            if (LOWORD(wp) == ID_CONECTAR) {
                conectarConServidor(hwnd);
            }

            if (LOWORD(wp) == ID_DESCONECTAR) {
                desconectarDelServidor(true);
            }

            if (LOWORD(wp) == ID_REGISTRAR) {
                char nombre[100];
                GetWindowTextA(hNombre, nombre, sizeof(nombre));

                if (std::strlen(nombre) == 0) {
                    MessageBoxA(hwnd, "Escribe tu nombre antes de registrarte.", "Aviso", MB_OK);
                    break;
                }

                enviarLinea(std::string("NAME|") + nombre);
                EnableWindow(hNombre, FALSE);
                EnableWindow(hRegistrar, FALSE);
                SetWindowTextA(hEstado, "Esperando a los demas jugadores...");
            }

            if (LOWORD(wp) == ID_BUZZER) {
                enviarLinea("BUZZ");
                EnableWindow(hBuzzer, FALSE);
                InvalidateRect(hBuzzer, NULL, TRUE);
                detenerTemporizador("Esperando servidor");
                SetWindowTextA(hEstado, "Buzzer enviado. Esperando turno...");
            }

            if (LOWORD(wp) == ID_ENVIAR_RESPUESTA && turnoParaResponder) {
                char respuesta[200];
                GetWindowTextA(hRespuesta, respuesta, sizeof(respuesta));

                enviarLinea(std::string("ANSWER|") + respuesta);
                EnableWindow(hRespuesta, FALSE);
                EnableWindow(hEnviarRespuesta, FALSE);
                turnoParaResponder = false;
                detenerTemporizador("Respuesta enviada");
                SetWindowTextA(hEstado, "Respuesta enviada.");
            }
            break;

        case WM_TIMER:
            if (wp == ID_TIMER_JUEGO) {
                segundosRestantes--;
                if (segundosRestantes > 0) {
                    mostrarTiempo();
                } else {
                    KillTimer(hwnd, ID_TIMER_JUEGO);
                    SetWindowTextA(hTiempo, "Tiempo agotado");

                    if (turnoParaResponder) {
                        EnableWindow(hRespuesta, FALSE);
                        EnableWindow(hEnviarRespuesta, FALSE);
                        turnoParaResponder = false;
                        SetWindowTextA(hEstado, "Se acabo tu tiempo para responder.");
                    } else {
                        EnableWindow(hBuzzer, FALSE);
                        SetWindowTextA(hEstado, "Se acabo el tiempo del buzzer.");
                    }
                }
            }
            break;

        case WM_SOCKET_MSG: {
            std::string* mensaje = (std::string*)lp;
            procesarMensajeServidor(*mensaje);
            if (!conectado && mensaje->rfind("INFO|Se perdio", 0) == 0) {
                bloquearControlesJuego();
                EnableWindow(hIPServidor, TRUE);
                EnableWindow(hConectar, TRUE);
                EnableWindow(hDesconectar, FALSE);
            }
            delete mensaje;
            break;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(245, 250, 255));
            SetBkColor(hdc, RGB(28, 43, 58));
            return (LRESULT)brochaFondoCliente;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(25, 40, 55));
            SetBkColor(hdc, RGB(240, 248, 255));
            return (LRESULT)brochaPanelCliente;
        }

        case WM_CTLCOLORLISTBOX: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(245, 250, 255));
            SetBkColor(hdc, RGB(28, 43, 58));
            return (LRESULT)brochaFondoCliente;
        }

        case WM_DRAWITEM: {
            DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lp;
            if (dis->CtlID == ID_BUZZER) {
                bool habilitado = IsWindowEnabled(hBuzzer);
                COLORREF colorFondo = habilitado ? RGB(255, 184, 77) : RGB(105, 118, 130);
                COLORREF colorTexto = habilitado ? RGB(28, 43, 58) : RGB(230, 235, 240);

                HBRUSH brochaBuzzer = CreateSolidBrush(colorFondo);
                FillRect(dis->hDC, &dis->rcItem, brochaBuzzer);
                DeleteObject(brochaBuzzer);

                SetBkMode(dis->hDC, TRANSPARENT);
                SetTextColor(dis->hDC, colorTexto);
                DrawTextA(dis->hDC, "BUZZER", -1, &dis->rcItem,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                if (dis->itemState & ODS_FOCUS) {
                    DrawFocusRect(dis->hDC, &dis->rcItem);
                }

                return TRUE;
            }
            break;
        }

        case WM_DESTROY:
            desconectarDelServidor(true);
            KillTimer(hwnd, ID_TIMER_JUEGO);
            PostQuitMessage(0);
            break;
    }

    return DefWindowProc(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    srand((unsigned int)time(NULL));

    // Registro de la clase de ventana principal del cliente.
    WNDCLASSA wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "QuizClienteClass";
    wc.hbrBackground = brochaFondoCliente;
    RegisterClassA(&wc);

    HWND hwnd = CreateWindowA("QuizClienteClass", "Cliente Quiz Multijugador",
                              WS_VISIBLE | WS_OVERLAPPEDWINDOW,
                              420, 180, 560, 520, NULL, NULL, hInst, NULL);
    hVentana = hwnd;

    // Inicializacion de WinSock para poder usar sockets TCP.
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        MessageBoxA(hwnd, "No se pudo iniciar WinSock.", "Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    SetWindowTextA(hEstado, "Para la misma PC usa 127.0.0.1. Para otra PC usa la IP del servidor.");

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    WSACleanup();
    return 0;
}
