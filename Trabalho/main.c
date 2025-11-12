#include <GL/glut.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <portaudio.h>
#include <string.h>

// --- Definições e Constantes ---
#define WINDOW_WIDTH 1000
#define WINDOW_HEIGHT 600
#define NUM_BARS 64
#define MAX_BAR_HEIGHT 0.9f
#define MIN_BAR_HEIGHT 0.05f
#define ANIMATION_SPEED 0.05f
#define SAMPLE_RATE 44100
#define FRAMES_PER_BUFFER 512

// --- Enums ---
typedef enum {
    MODE_BARS,
    MODE_LINE
} VisualizationMode;

// --- Variáveis Globais ---
float bar_heights[NUM_BARS];
float amplitude_spectrum[NUM_BARS];
float frequency_bands[NUM_BARS];
float color_time = 0.0f;
int is_playing = 1;
PaStream *stream;
VisualizationMode viz_mode = MODE_BARS;
float sensitivity = 8.0f; // Sensibilidade padrão

// Buffers para FFT simplificada
float audio_buffer[FRAMES_PER_BUFFER * 2];
int buffer_index = 0;

// --- Função auxiliar: mapeia frequência para cor ---
void get_frequency_color(float intensity, float *r, float *g, float *b) {
    if (intensity < 0.25f) {
        float t = intensity / 0.25f;
        *r = t;
        *g = 1.0f;
        *b = 0.0f;
    } else if (intensity < 0.5f) {
        float t = (intensity - 0.25f) / 0.25f;
        *r = 1.0f;
        *g = 1.0f - (t * 0.5f);
        *b = 0.0f;
    } else if (intensity < 0.75f) {
        float t = (intensity - 0.5f) / 0.25f;
        *r = 1.0f;
        *g = 0.5f - (t * 0.5f);
        *b = 0.0f;
    } else {
        *r = 1.0f;
        *g = 0.0f;
        *b = 0.0f;
    }
}

// --- Calcula frequência central de cada banda ---
float get_band_frequency(int band_index) {
    // Distribuição logarítmica de frequências (20Hz a 20kHz)
    float min_freq = 20.0f;
    float max_freq = 20000.0f;
    float log_min = log10(min_freq);
    float log_max = log10(max_freq);
    
    float t = (float)band_index / (float)(NUM_BARS - 1);
    float log_freq = log_min + t * (log_max - log_min);
    
    return pow(10.0f, log_freq);
}

// --- Análise de frequência simplificada ---
void analyze_frequencies() {
    int i, j;
    float sum;
    int samples_per_band;
    
    samples_per_band = FRAMES_PER_BUFFER / NUM_BARS;
    
    for (i = 0; i < NUM_BARS; i++) {
        sum = 0.0f;
        
        for (j = 0; j < samples_per_band; j++) {
            int idx = i * samples_per_band + j;
            if (idx < FRAMES_PER_BUFFER) {
                float sample = audio_buffer[idx];
                float weight = 1.0f + (float)i / NUM_BARS;
                sum += fabs(sample) * weight;
            }
        }
        
        frequency_bands[i] = sum / samples_per_band;
    }
}

// --- Função de callback do PortAudio ---
static int audioCallback(const void *inputBuffer, void *outputBuffer,
                         unsigned long framesPerBuffer,
                         const PaStreamCallbackTimeInfo *timeInfo,
                         PaStreamCallbackFlags statusFlags,
                         void *userData)
{
    const float *in = (const float *)inputBuffer;
    unsigned long i;

    if (in == NULL)
        return paContinue;

    for (i = 0; i < framesPerBuffer && i < FRAMES_PER_BUFFER; i++) {
        audio_buffer[i] = in[i];
    }

    analyze_frequencies();

    for (i = 0; i < NUM_BARS; i++) {
        amplitude_spectrum[i] = frequency_bands[i];
    }

    return paContinue;
}

// --- Atualiza alturas das barras ---
void update_bar_heights() {
    int i;
    float target;

    for (i = 0; i < NUM_BARS; i++) {
        target = amplitude_spectrum[i] * sensitivity;
        
        if (target > MAX_BAR_HEIGHT)
            target = MAX_BAR_HEIGHT;
        if (target < MIN_BAR_HEIGHT)
            target = MIN_BAR_HEIGHT;

        bar_heights[i] += (target - bar_heights[i]) * 0.25f;
    }
}

// --- Desenha texto (frequência em Hz) ---
void draw_text(float x, float y, const char *text) {
    glRasterPos2f(x, y);
    while (*text) {
        glutBitmapCharacter(GLUT_BITMAP_HELVETICA_10, *text);
        text++;
    }
}

// --- Desenho em modo BARRAS ---
void draw_bars() {
    int i;
    float bar_width = 2.0f / NUM_BARS;
    float x_start = -1.0f;
    float height, x_pos;
    float r, g, b;
    char freq_text[32];

    for (i = 0; i < NUM_BARS; i++) {
        height = bar_heights[i];
        x_pos = x_start + i * bar_width;

        float intensity = height / MAX_BAR_HEIGHT;
        get_frequency_color(intensity, &r, &g, &b);

        glColor3f(r, g, b);

        glBegin(GL_QUADS);
        glVertex2f(x_pos, -height / 2.0f);
        glVertex2f(x_pos + bar_width * 0.85f, -height / 2.0f);
        glVertex2f(x_pos + bar_width * 0.85f, height / 2.0f);
        glVertex2f(x_pos, height / 2.0f);
        glEnd();

        // Desenha frequência abaixo da barra
        if (i % 8 == 0) { // Mostra a cada 8 barras para não poluir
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

// --- Desenho em modo LINHA (linha única) ---
void draw_line() {
    int i;
    float bar_width = 2.0f / NUM_BARS;
    float x_start = -1.0f;
    float height, x_pos;
    float r, g, b;

    glLineWidth(4.0f);
    
    // Linha de base
    glColor3f(0.3f, 0.3f, 0.3f);
    glBegin(GL_LINES);
    glVertex2f(-1.0f, 0.0f);
    glVertex2f(1.0f, 0.0f);
    glEnd();
    
    // Linha principal
    glBegin(GL_LINE_STRIP);
    for (i = 0; i < NUM_BARS; i++) {
        height = bar_heights[i];
        x_pos = x_start + i * bar_width + bar_width / 2.0f;

        float intensity = height / MAX_BAR_HEIGHT;
        get_frequency_color(intensity, &r, &g, &b);
        glColor3f(r, g, b);

        glVertex2f(x_pos, height);
    }
    glEnd();
    
    // Preenchimento abaixo da linha
    glBegin(GL_TRIANGLE_STRIP);
    for (i = 0; i < NUM_BARS; i++) {
        height = bar_heights[i];
        x_pos = x_start + i * bar_width + bar_width / 2.0f;

        float intensity = height / MAX_BAR_HEIGHT;
        get_frequency_color(intensity, &r, &g, &b);
        
        glColor4f(r, g, b, 0.3f);
        glVertex2f(x_pos, 0.0f);
        glColor4f(r, g, b, 0.6f);
        glVertex2f(x_pos, height);
    }
    glEnd();
}

// --- Desenha interface ---
void draw_ui() {
    char mode_text[64];
    char status_text[64];
    char sensitivity_text[64];
    
    glColor3f(1.0f, 1.0f, 0.0f);
    sprintf(mode_text, "Modo: %s", viz_mode == MODE_BARS ? "BARRAS" : "LINHA");
    draw_text(-0.98f, 0.92f, mode_text);
    
    glColor3f(0.0f, 1.0f, 0.0f);
    sprintf(status_text, "Status: %s", is_playing ? "ATIVO" : "PAUSADO");
    draw_text(-0.98f, 0.85f, status_text);
    
    glColor3f(0.0f, 0.8f, 1.0f);
    sprintf(sensitivity_text, "Sensibilidade: %.1f", sensitivity);
    draw_text(-0.98f, 0.78f, sensitivity_text);
    
    // Legenda Hz no modo barras
    if (viz_mode == MODE_BARS) {
        glColor3f(0.6f, 0.6f, 0.6f);
        draw_text(0.7f, -0.75f, "Hz");
    }
}

// --- Desenho principal ---
void display() {
    glClear(GL_COLOR_BUFFER_BIT);
    glLoadIdentity();

    if (viz_mode == MODE_BARS) {
        draw_bars();
    } else if (viz_mode == MODE_LINE) {
        draw_line();
    }

    draw_ui();
    glutSwapBuffers();
}

// --- Timer ---
void timer(int value) {
    if (is_playing) {
        color_time += ANIMATION_SPEED;
        update_bar_heights();
        glutPostRedisplay();
    }
    glutTimerFunc(16, timer, 0);
}

// --- Inicialização ---
void init() {
    int i;

    for (i = 0; i < NUM_BARS; i++) {
        bar_heights[i] = MIN_BAR_HEIGHT;
        amplitude_spectrum[i] = 0.0f;
        frequency_bands[i] = 0.0f;
    }

    for (i = 0; i < FRAMES_PER_BUFFER * 2; i++) {
        audio_buffer[i] = 0.0f;
    }

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    glClearColor(0.05f, 0.05f, 0.1f, 1.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LINE_SMOOTH);
    glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);
    
    srand(time(NULL));
}

// --- Inicializa stream de áudio ---
void init_audio_stream() {
    PaStreamParameters inputParameters;
    PaDeviceIndex deviceIndex;
    PaError err;
    
    deviceIndex = Pa_GetDefaultInputDevice();
    
    if (deviceIndex == paNoDevice) {
        printf("ERRO: Nenhum dispositivo de entrada encontrado!\n");
        return;
    }

    printf("Usando microfone: %s\n", Pa_GetDeviceInfo(deviceIndex)->name);

    memset(&inputParameters, 0, sizeof(inputParameters));
    inputParameters.device = deviceIndex;
    inputParameters.channelCount = 1;
    inputParameters.sampleFormat = paFloat32;
    inputParameters.suggestedLatency = Pa_GetDeviceInfo(deviceIndex)->defaultLowInputLatency;
    inputParameters.hostApiSpecificStreamInfo = NULL;

    err = Pa_OpenStream(&stream, &inputParameters, NULL, SAMPLE_RATE,
                        FRAMES_PER_BUFFER, paClipOff, audioCallback, NULL);
    
    if (err != paNoError) {
        printf("ERRO ao abrir stream: %s\n", Pa_GetErrorText(err));
        return;
    }
    
    Pa_StartStream(stream);
}

// --- Mouse ---
void mouse(int button, int state, int x, int y) {
    if (button == GLUT_LEFT_BUTTON && state == GLUT_DOWN) {
        // Alterna o modo de visualização ao clicar
        if (viz_mode == MODE_BARS) {
            viz_mode = MODE_LINE;
            printf("Modo alterado para: LINHA\n");
        } else {
            viz_mode = MODE_BARS;
            printf("Modo alterado para: BARRAS\n");
        }
        glutPostRedisplay();
    }
}

// --- Teclas especiais (setas) ---
void special_keys(int key, int x, int y) {
    switch (key) {
        case GLUT_KEY_UP:
            sensitivity += 1.0f;
            if (sensitivity > 50.0f)
                sensitivity = 50.0f;
            printf("Sensibilidade: %.1f\n", sensitivity);
            break;
            
        case GLUT_KEY_DOWN:
            sensitivity -= 1.0f;
            if (sensitivity < 1.0f)
                sensitivity = 1.0f;
            printf("Sensibilidade: %.1f\n", sensitivity);
            break;
    }
}

// --- Teclado ---
void keyboard(unsigned char key, int x, int y) {
    int i;

    switch (key) {
        case 27: // ESC
            if (stream) {
                Pa_StopStream(stream);
                Pa_CloseStream(stream);
            }
            Pa_Terminate();
            exit(0);
            break;

        case ' ': // Espaço
            is_playing = !is_playing;
            printf("Reproducao: %s\n", is_playing ? "ATIVA" : "PAUSADA");
            break;

        case 'r':
        case 'R':
            for (i = 0; i < NUM_BARS; i++)
                bar_heights[i] = MIN_BAR_HEIGHT;
            color_time = 0.0f;
            is_playing = 1;
            printf("Reiniciado.\n");
            break;

        case 'm':
        case 'M':
            if (viz_mode == MODE_BARS) {
                viz_mode = MODE_LINE;
                printf("Modo alterado para: LINHA\n");
            } else {
                viz_mode = MODE_BARS;
                printf("Modo alterado para: BARRAS\n");
            }
            glutPostRedisplay();
            break;
    }
}

// --- Principal ---
int main(int argc, char **argv) {
    PaError err;

    // Inicializa PortAudio
    err = Pa_Initialize();
    if (err != paNoError) {
        printf("ERRO ao inicializar PortAudio: %s\n", Pa_GetErrorText(err));
        return -1;
    }

    // Inicializa stream de áudio
    init_audio_stream();

    // Inicializa GLUT
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB);
    glutInitWindowSize(WINDOW_WIDTH, WINDOW_HEIGHT);
    glutCreateWindow("Visualizador de Audio - OpenGL + PortAudio");

    init();

    glutDisplayFunc(display);
    glutKeyboardFunc(keyboard);
    glutSpecialFunc(special_keys);
    glutMouseFunc(mouse);
    glutTimerFunc(16, timer, 0);

    printf("\n=== VISUALIZADOR DE AUDIO ===\n");
    printf("Controles:\n");
    printf("  [CLIQUE]     - Alternar modo (Barras/Linha)\n");
    printf("  [SETA CIMA]  - Aumentar sensibilidade\n");
    printf("  [SETA BAIXO] - Diminuir sensibilidade\n");
    printf("  [ESPACO]     - Pausar/Retomar\n");
    printf("  [M]          - Alternar modo (Barras/Linha)\n");
    printf("  [R]          - Reiniciar visualizacao\n");
    printf("  [ESC]        - Sair\n");
    printf("\nCores:\n");
    printf("  Verde   - Frequencias baixas (graves)\n");
    printf("  Amarelo - Frequencias médias\n");
    printf("  Laranja - Frequencias altas\n");
    printf("  Vermelho- Frequencias muito altas (agudos)\n\n");

    glutMainLoop();

    Pa_Terminate();
    return 0;
}
