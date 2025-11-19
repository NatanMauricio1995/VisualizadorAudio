#include <GL/glut.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <portaudio.h>
#include <string.h>
#include <ctype.h>

// --- Definições e Constantes ---
#define WINDOW_WIDTH 1000
#define WINDOW_HEIGHT 600
#define NUM_BARS 64
#define MAX_BAR_HEIGHT 0.9f
#define MIN_BAR_HEIGHT 0.01f // Reduzido para um visual mais limpo
#define ANIMATION_SPEED 0.05f
#define SAMPLE_RATE 44100
#define FRAMES_PER_BUFFER 512

// --- Enums ---
typedef enum {
    MODE_BARS,
    MODE_LINE,
    MODE_WAVEFORM // Novo modo
} VisualizationMode;

// --- Variáveis Globais ---
float bar_heights[NUM_BARS];
float amplitude_spectrum[NUM_BARS];
float frequency_bands[NUM_BARS];
float color_time = 0.0f;
int is_playing = 1;
PaStream *stream = NULL;
VisualizationMode viz_mode = MODE_BARS;
float sensitivity = 8.0f; // Sensibilidade padrão (ajustável até 100)

// Buffers para FFT simplificada / áudio
// armazenamos FRAMES_PER_BUFFER amostras mono resultantes (média L/R quando capturamos estéreo)
float audio_buffer[FRAMES_PER_BUFFER];
int buffer_index = 0;
int inputChannels = 1; // detectado no init_audio_stream

// --- Protótipos ---
void print_menu_status();
void init_audio_stream();
void analyze_frequencies();

// --- Função auxiliar: mapeia frequência para cor (verde->amarelo->laranja->vermelho) ---
void get_frequency_color(float intensity, float *r, float *g, float *b) {
    if (intensity < 0.0f) intensity = 0.0f;
    if (intensity > 1.0f) intensity = 1.0f;

    if (intensity <= 0.33f) {
        float t = (intensity) / 0.33f;
        *r = t;
        *g = 1.0f;
        *b = 0.0f;
    } else if (intensity <= 0.66f) {
        float t = (intensity - 0.33f) / 0.33f;
        *r = 1.0f;
        *g = 1.0f - t * 0.5f; // 1 -> 0.5
        *b = 0.0f;
    } else {
        float t = (intensity - 0.66f) / 0.34f;
        *r = 1.0f;
        *g = 0.5f - t * 0.5f; // 0.5 -> 0.0
        if (*g < 0.0f) *g = 0.0f;
        *b = 0.0f;
    }

    float saturation = 0.8f + intensity * 0.2f;
    *r *= saturation;
    *g *= saturation;
    *b *= saturation;

    float min_brightness = 0.12f;
    *r = *r * (1.0f - min_brightness) + min_brightness;
    *g = *g * (1.0f - min_brightness) + min_brightness;
    *b = *b * (1.0f - min_brightness) + min_brightness;
}

// --- Calcula frequência central de cada banda (mantido) ---
float get_band_frequency(int band_index) {
    float min_freq = 20.0f;
    float max_freq = 20000.0f;
    float log_min = log10(min_freq);
    float log_max = log10(max_freq);

    float t = (float)band_index / (float)(NUM_BARS - 1);
    float log_freq = log_min + t * (log_max - log_min);

    return pow(10.0f, log_freq);
}

// --- Análise de frequência simplificada (mantido) ---
void analyze_frequencies() {
    int i, j;
    float sum;
    int samples_per_band;

    samples_per_band = FRAMES_PER_BUFFER / NUM_BARS;
    if (samples_per_band < 1) samples_per_band = 1;

    for (i = 0; i < NUM_BARS; i++) {
        sum = 0.0f;

        for (j = 0; j < samples_per_band; j++) {
            int idx = i * samples_per_band + j;
            if (idx < FRAMES_PER_BUFFER) {
                float sample = audio_buffer[idx];
                float weight = 1.0f + (float)i / NUM_BARS;
                sum += fabsf(sample) * weight;
            }
        }

        frequency_bands[i] = sum / (float)samples_per_band;
    }
}

// --- Função de callback do PortAudio (trata mono/estéreo: média L+R quando inputChannels==2) ---
static int audioCallback(const void *inputBuffer, void *outputBuffer,
                         unsigned long framesPerBuffer,
                         const PaStreamCallbackTimeInfo *timeInfo,
                         PaStreamCallbackFlags statusFlags,
                         void *userData)
{
    (void) outputBuffer;
    (void) timeInfo;
    (void) statusFlags;
    (void) userData;

    const float *in = (const float *)inputBuffer;
    unsigned long i;

    if (in == NULL) {
        // no input ; keep silence
        for (i = 0; i < FRAMES_PER_BUFFER; i++) audio_buffer[i] = 0.0f;
        return paContinue;
    }

    if (inputChannels >= 2) {
        // buffer interleaved: L R L R ...
        for (i = 0; i < framesPerBuffer && i < FRAMES_PER_BUFFER; i++) {
            audio_buffer[i] = (in[i * 2] + in[i * 2 + 1]) * 0.5f;
        }
    } else {
        // mono input
        for (i = 0; i < framesPerBuffer && i < FRAMES_PER_BUFFER; i++) {
            audio_buffer[i] = in[i];
        }
    }

    // Zero-fill rest if any
    for ( ; i < FRAMES_PER_BUFFER; i++) {
        audio_buffer[i] = 0.0f;
    }

    analyze_frequencies();

    for (i = 0; i < NUM_BARS; i++) {
        amplitude_spectrum[i] = frequency_bands[i];
    }

    return paContinue;
}

// --- Atualiza alturas das barras (mantido) ---
void update_bar_heights() {
    int i;
    float target;

    for (i = 0; i < NUM_BARS; i++) {
        target = amplitude_spectrum[i] * sensitivity;

        if (target > MAX_BAR_HEIGHT)
            target = MAX_BAR_HEIGHT;
        if (target < MIN_BAR_HEIGHT)
            target = MIN_BAR_HEIGHT;

        if (target > bar_heights[i]) {
            bar_heights[i] += (target - bar_heights[i]) * 0.4f;
        } else {
            bar_heights[i] += (target - bar_heights[i]) * 0.15f;
        }
    }
}

// --- Desenha texto (frequência em Hz) (mantido) ---
void draw_text(float x, float y, const char *text) {
    glRasterPos2f(x, y);
    while (*text) {
        glutBitmapCharacter(GLUT_BITMAP_HELVETICA_10, *text);
        text++;
    }
}

// --- Desenho em modo BARRAS (Aprimorado com gradiente e simetria) ---
void draw_bars() {
    int i;
    float bar_width = 2.0f / NUM_BARS;
    float x_start = -1.0f;
    float height, x_pos;
    float r, g, b;
    char freq_text[32];

    glLineWidth(1.0f);

    for (i = 0; i < NUM_BARS; i++) {
        height = bar_heights[i];
        x_pos = x_start + i * bar_width;

        float intensity = height / MAX_BAR_HEIGHT;
        if (intensity < 0.0f) intensity = 0.0f;
        if (intensity > 1.0f) intensity = 1.0f;
        get_frequency_color(intensity, &r, &g, &b);

        glBegin(GL_QUADS);
            glColor4f(r * 0.45f, g * 0.45f, b * 0.45f, 1.0f);
            glVertex2f(x_pos, -height / 2.0f);
            glVertex2f(x_pos + bar_width * 0.85f, -height / 2.0f);

            glColor4f(r, g, b, 1.0f);
            glVertex2f(x_pos + bar_width * 0.85f, height / 2.0f);
            glVertex2f(x_pos, height / 2.0f);
        glEnd();

        glColor3f(0.0f, 0.0f, 0.0f);
        glBegin(GL_LINE_LOOP);
            glVertex2f(x_pos, -height / 2.0f);
            glVertex2f(x_pos + bar_width * 0.85f, -height / 2.0f);
            glVertex2f(x_pos + bar_width * 0.85f, height / 2.0f);
            glVertex2f(x_pos, height / 2.0f);
        glEnd();

        if (i % 8 == 0) {
            glColor3f(0.9f, 0.9f, 0.9f);
            float freq = get_band_frequency(i);

            if (freq < 1000.0f) {
                sprintf(freq_text, "%.0f", freq);
            } else {
                sprintf(freq_text, "%.1fk", freq / 1000.0f);
            }

            draw_text(x_pos + bar_width * 0.1f, -0.75f, freq_text);
        }
    }
}

// --- Desenho em modo LINHA (Aprimorado com preenchimento e suavização) ---
void draw_line() {
    int i;
    float bar_width = 2.0f / NUM_BARS;
    float x_start = -1.0f;
    float height, x_pos;
    float r, g, b;

    glBegin(GL_TRIANGLE_STRIP);
    for (i = 0; i < NUM_BARS; i++) {
        height = bar_heights[i];
        x_pos = x_start + i * bar_width + bar_width / 2.0f;

        float intensity = height / MAX_BAR_HEIGHT;
        if (intensity < 0.0f) intensity = 0.0f;
        if (intensity > 1.0f) intensity = 1.0f;
        get_frequency_color(intensity, &r, &g, &b);

        glColor4f(r, g, b, 0.0f);
        glVertex2f(x_pos, 0.0f);

        glColor4f(r, g, b, 0.4f);
        glVertex2f(x_pos, height);
    }
    glEnd();

    glLineWidth(3.0f);
    glBegin(GL_LINE_STRIP);
    for (i = 0; i < NUM_BARS; i++) {
        height = bar_heights[i];
        x_pos = x_start + i * bar_width + bar_width / 2.0f;

        float intensity = height / MAX_BAR_HEIGHT;
        if (intensity < 0.0f) intensity = 0.0f;
        if (intensity > 1.0f) intensity = 1.0f;
        get_frequency_color(intensity, &r, &g, &b);
        glColor3f(r, g, b);

        glVertex2f(x_pos, height);
    }
    glEnd();

    glLineWidth(1.0f);
    glColor3f(0.3f, 0.3f, 0.3f);
    glBegin(GL_LINES);
    glVertex2f(-1.0f, 0.0f);
    glVertex2f(1.0f, 0.0f);
    glEnd();
}

// --- Desenho em modo WAVEFORM (Novo modo) ---
void draw_waveform() {
    int i;
    float x_pos;
    float r, g, b;

    float pulse = (sinf(color_time * 0.5f) + 1.0f) / 2.0f;
    r = 0.2f + pulse * 0.1f;
    g = 0.5f + pulse * 0.2f;
    b = 0.8f + pulse * 0.1f;
    glColor3f(r, g, b);

    glLineWidth(2.0f);
    glBegin(GL_LINE_STRIP);

    for (i = 0; i < FRAMES_PER_BUFFER; i++) {
        x_pos = (float)i / (FRAMES_PER_BUFFER - 1) * 2.0f - 1.0f;
        float y_pos = audio_buffer[i] * 0.8f;
        glVertex2f(x_pos, y_pos);
    }

    glEnd();
}

// --- Desenha interface (Aprimorado) ---
void draw_ui() {
    char mode_text[64];
    char sensitivity_text[64];

    glColor3f(1.0f, 1.0f, 0.0f);

    switch (viz_mode) {
        case MODE_BARS:
            sprintf(mode_text, "Modo: ESPECTRO (Barras)");
            break;
        case MODE_LINE:
            sprintf(mode_text, "Modo: ESPECTRO (Linha)");
            break;
        case MODE_WAVEFORM:
            sprintf(mode_text, "Modo: ONDA (Waveform)");
            break;
    }
    draw_text(-0.98f, 0.92f, mode_text);

    glColor3f(0.0f, 0.8f, 1.0f);
    sprintf(sensitivity_text, "Sensibilidade: %.1f", sensitivity);
    draw_text(-0.98f, 0.85f, sensitivity_text);

    if (viz_mode == MODE_BARS) {
        glColor3f(0.6f, 0.6f, 0.6f);
        draw_text(0.7f, -0.75f, "Hz");
    }
}

// --- Desenho principal (mantido, mas com novo modo) ---
void display() {
    glClear(GL_COLOR_BUFFER_BIT);
    glLoadIdentity();

    if (viz_mode == MODE_BARS) {
        draw_bars();
    } else if (viz_mode == MODE_LINE) {
        draw_line();
    } else if (viz_mode == MODE_WAVEFORM) {
        draw_waveform();
    }

    draw_ui();
    glutSwapBuffers();
}

// --- Timer (mantido) ---
void timer(int value) {
    if (is_playing) {
        color_time += ANIMATION_SPEED;
        update_bar_heights();
        glutPostRedisplay();
    }
    glutTimerFunc(16, timer, 0);
}

// --- Inicialização (Fundo mais escuro e suave) ---
void init() {
    int i;

    for (i = 0; i < NUM_BARS; i++) {
        bar_heights[i] = MIN_BAR_HEIGHT;
        amplitude_spectrum[i] = 0.0f;
        frequency_bands[i] = 0.0f;
    }

    for (i = 0; i < FRAMES_PER_BUFFER; i++) {
        audio_buffer[i] = 0.0f;
    }

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glClearColor(0.02f, 0.02f, 0.05f, 1.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LINE_SMOOTH);
    glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);

    srand((unsigned int)time(NULL));
}

// --- Inicializa stream de áudio (FALBACK para microfone padrão) ---
void init_audio_stream() {
    PaStreamParameters inputParameters;
    PaDeviceIndex deviceIndex;
    PaError err;

    deviceIndex = Pa_GetDefaultInputDevice();
    if (deviceIndex == paNoDevice) {
        printf("ERRO: Nenhum dispositivo de entrada encontrado!\n");
        return;
    }

    const PaDeviceInfo *di = Pa_GetDeviceInfo(deviceIndex);
    if (!di) {
        printf("ERRO: Não foi possível obter informações do dispositivo!\n");
        return;
    }

    // Detectar canais de entrada disponíveis (use até 2 para média L/R)
    if (di->maxInputChannels >= 2) {
        inputChannels = 2;
    } else {
        inputChannels = 1;
    }

    printf("Usando dispositivo de entrada: %s (canais: %d)\n", di->name, inputChannels);

    memset(&inputParameters, 0, sizeof(inputParameters));
    inputParameters.device = deviceIndex;
    inputParameters.channelCount = inputChannels;
    inputParameters.sampleFormat = paFloat32;
    inputParameters.suggestedLatency = di->defaultLowInputLatency;
    inputParameters.hostApiSpecificStreamInfo = NULL;

    err = Pa_OpenStream(&stream, &inputParameters, NULL, SAMPLE_RATE,
                        FRAMES_PER_BUFFER, paClipOff, audioCallback, NULL);

    if (err != paNoError) {
        printf("ERRO ao abrir stream: %s\n", Pa_GetErrorText(err));
        stream = NULL;
        return;
    }

    err = Pa_StartStream(stream);
    if (err != paNoError) {
        printf("ERRO ao iniciar stream: %s\n", Pa_GetErrorText(err));
        Pa_CloseStream(stream);
        stream = NULL;
        return;
    }

    printf("Stream de áudio iniciado com sucesso.\n");
}

// --- Imprime o menu melhorado e limpa a tela antes de exibir ---
void print_menu_status() {
    const char *mode_str;

#ifdef _WIN32
    system("cls");
#else
    system("clear");
#endif

    switch (viz_mode) {
        case MODE_BARS: mode_str = "ESPECTRO (Barras)"; break;
        case MODE_LINE: mode_str = "ESPECTRO (Linha)"; break;
        case MODE_WAVEFORM: mode_str = "ONDA (Waveform)"; break;
        default: mode_str = "DESCONHECIDO"; break;
    }

    printf("\n================= VISUALIZADOR DE ÁUDIO =================\n");
    printf("Clique Esquerdo .................. Alternar modo\n");
    printf("Seta Para Cima ................... Aumentar sensibilidade\n");
    printf("Seta Para Baixo .................. Diminuir sensibilidade\n");
    printf("Espaço ........................... Pausar / Retomar\n");
    printf("R ................................ Reiniciar\n");
    printf("ESC .............................. Sair\n");
    printf("----------------------------------------------------------\n");
    printf("Modo atual       : %s\n", mode_str);
    printf("Sensibilidade    : %.1f\n", sensitivity);
    printf("==========================================================\n\n");
}

// --- Mouse (Aprimorado para alternar entre 3 modos) ---
void mouse(int button, int state, int x, int y) {
    (void)x; (void)y;
    if (button == GLUT_LEFT_BUTTON && state == GLUT_DOWN) {
        if (viz_mode == MODE_BARS) {
            viz_mode = MODE_LINE;
        } else if (viz_mode == MODE_LINE) {
            viz_mode = MODE_WAVEFORM;
        } else {
            viz_mode = MODE_BARS;
        }
        print_menu_status();
        glutPostRedisplay();
    }
}

// --- Teclas especiais (setas) ---
void special_keys(int key, int x, int y) {
    (void)x; (void)y;
    switch (key) {
        case GLUT_KEY_UP:
            sensitivity += 1.0f;
            if (sensitivity > 100.0f)
                sensitivity = 100.0f;
            print_menu_status();
            break;

        case GLUT_KEY_DOWN:
            sensitivity -= 1.0f;
            if (sensitivity < 1.0f)
                sensitivity = 1.0f;
            print_menu_status();
            break;
    }
}

// --- Teclado (Aprimorado para alternar entre 3 modos) ---
void keyboard(unsigned char key, int x, int y) {
    (void)x; (void)y;
    int i;

    switch (key) {
        case 27: // ESC
            if (stream) {
                Pa_StopStream(stream);
                Pa_CloseStream(stream);
                stream = NULL;
            }
            Pa_Terminate();
            exit(0);
            break;

        case ' ': // Espaço (pausa/retoma)
            is_playing = !is_playing;
            print_menu_status();
            break;

        case 'r':
        case 'R':
            for (i = 0; i < NUM_BARS; i++)
                bar_heights[i] = MIN_BAR_HEIGHT;
            color_time = 0.0f;
            is_playing = 1;
            print_menu_status();
            break;

        case 'm':
        case 'M':
            if (viz_mode == MODE_BARS) {
                viz_mode = MODE_LINE;
            } else if (viz_mode == MODE_LINE) {
                viz_mode = MODE_WAVEFORM;
            } else {
                viz_mode = MODE_BARS;
            }
            print_menu_status();
            glutPostRedisplay();
            break;
    }
}

// --- Principal (mantido) ---
int main(int argc, char **argv) {
    PaError err;

    err = Pa_Initialize();
    if (err != paNoError) {
        printf("ERRO ao inicializar PortAudio: %s\n", Pa_GetErrorText(err));
        return -1;
    }

    init_audio_stream();

    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB);
    glutInitWindowSize(WINDOW_WIDTH, WINDOW_HEIGHT);
    glutCreateWindow("Visualizador de Audio Aprimorado - OpenGL + PortAudio");

    init();

    glutDisplayFunc(display);
    glutKeyboardFunc(keyboard);
    glutSpecialFunc(special_keys);
    glutMouseFunc(mouse);
    glutTimerFunc(16, timer, 0);

    print_menu_status();

    glutMainLoop();

    if (stream) {
        Pa_StopStream(stream);
        Pa_CloseStream(stream);
        stream = NULL;
    }
    Pa_Terminate();
    return 0;
}
