/* =============================================================================
DOOM - Trabalho Prático Final (SSC0600 / SSC0601 - ICC I)
Jogo de tiro em primeira pessoa (estilo raycasting) feito em C com RayLib.

Autor: Joao Eduardo
NUSP: 17899209
Disciplina: SSC0600 / SSC0601 - Introducao a Engenharia da Computacao
Prof. Fernando Santos Osorio - USP/EESC

O jogo carrega mapas de um arquivo texto (mapa.txt), gera inimigos em
posicoes validas e alcancaveis, permite atirar neles, avanca por multiplas
fases (secoes de mapa) e ciclos com dificuldade crescente, e mantem um
arquivo de recorde (highscore.txt) e um placar com varios jogadores
(leaderboard.txt).
========================================================================== */

#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------------------------------------------------------------------------
Constantes de configuracao do jogo
------------------------------------------------------------------------- */
#define SPEED 2.5f                 // Velocidade de movimento do jogador
#define TILE_SIZE 50                // Tamanho (em pixels) de cada célula do mapa
#define NUM_RAYS 180                 // Quantidade de raios lançados por frame (resolução horizontal do 3D)
#define FOV (60.0f * DEG2RAD)        // Campo de visão do jogador, em radianos
#define PLAYER_RADIUS 12.0f           // Raio de colisão do jogador

#define MAX_ENEMIES 24               // Número máximo de inimigos simultâneos
#define MAX_SHOTS 30                  // Número máximo de tiros simultâneos na tela
#define MAX_LEADERBOARD_ENTRIES 10     // Máximo de jogadores guardados no placar
#define ENEMY_RADIUS 15.0f              // Raio de colisão dos inimigos
#define ENEMY_SPEED 0.8f                // Velocidade de perseguição dos inimigos
#define ENEMY_DETECT_RADIUS 250.0f       // Distância máxima para o inimigo notar o jogador
#define SHOT_SPEED 6.0f                  // Velocidade dos tiros
#define SHOT_RADIUS 4.0f                  // Raio de colisão dos tiros
#define SHOT_COOLDOWN 0.3f                 // Tempo mínimo entre tiros (segundos)
#define MAX_AMMO 12                          // Capacidade do carregador
#define RELOAD_TIME 1.2f                      // Tempo de recarga (segundos)

#define PROJECTION_SCALE 24000.0f              // Fator de escala para projeção de sprites em 3D
#define ENEMY_WORLD_SIZE 30.0f                   // Tamanho "real" do inimigo no mundo (para o sprite)
#define SHOT_WORLD_SIZE 10.0f                     // Tamanho "real" do tiro no mundo (para o sprite)

/* ---------------------------------------------------------------------------
Structs principais do jogo (typedefs)
------------------------------------------------------------------------- */

// Representa o jogador: posição, ângulo de visão e vida atual.
typedef struct {
    float x;
    float y;
    float angle;
    int health;
} Player;

// Representa um inimigo: posição e se está vivo ou não.
typedef struct {
    float x;
    float y;
    int alive;
} Enemy;

// Representa um tiro em voo: posição e direção (vetor unitário dx,dy).
typedef struct {
    float x;
    float y;
    float dx;
    float dy;
    int active;
} Shot;

// Guarda o estado geral da partida: pontuação, munição, flags de tela, etc.
typedef struct {
    int score;
    int enemiesAlive;
    int gameOver;
    int gameWon;
    int mapCompleted;
    int awaitingNameInput;
    int showLeaderboard;
    float shotCooldownTimer;
    int ammo;
    int maxAmmo;
    int reloading;
    float reloadTimer;
    char playerName[32];
    int playerNameLength;
} GameState;

// Uma entrada do placar: nome do jogador e sua melhor pontuação.
typedef struct {
    char name[32];
    int score;
} LeaderboardEntry;

/* Texturas globais dos sprites (parede, inimigo e tiro) e flags indicando
se cada uma foi carregada com sucesso (para permitir fallback em cor sólida). */
Texture2D wallTexture;
int wallTextureLoaded;
Texture2D enemyTexture;
int enemyTextureLoaded;
Texture2D shotTexture;
int shotTextureLoaded;

void FreeMap(int **map, int rows);

/* Uma "seção" de mapa: o jogo suporta até 4 fases diferentes carregadas do
mesmo arquivo mapa.txt, cada uma com suas próprias dimensões e matriz. */
typedef struct {
    int id;
    int rows;
    int cols;
    int **map;
} MapSection;

MapSection g_mapSections[4];
int g_mapSectionCount = 0;
int g_currentMapIndex = 0;
int g_currentCycle = 0;
int g_enemyMultiplier = 1;

/* ---------------------------------------------------------------------------
Funções de alocação/leitura/escrita de mapas
------------------------------------------------------------------------- */

// Aloca dinamicamente uma matriz rows x cols (vetor de ponteiros + linhas).
static int AllocateMap(int rows, int cols, int ***outMap)
{
    int **map = (int **)malloc(rows * sizeof(int *));
    if (map == NULL) return 0;

    for (int i = 0; i < rows; i++)
    {
        map[i] = (int *)malloc(cols * sizeof(int));
        if (map[i] == NULL)
        {
            for (int k = 0; k < i; k++) free(map[k]);
            free(map);
            return 0;
        }
    }

    *outMap = map;
    return 1;
}

// Lê rows*cols inteiros de um arquivo já aberto e preenche a matriz.
static int ReadMapMatrix(FILE *file, int rows, int cols, int **map)
{
    for (int i = 0; i < rows; i++)
    {
        for (int j = 0; j < cols; j++)
        {
            if (fscanf(file, "%d", &map[i][j]) != 1)
            {
                return 0;
            }
        }
    }
    return 1;
}

// Libera a memória de uma única seção de mapa.
static void FreeMapSection(MapSection *section)
{
    if (section->map != NULL)
    {
        FreeMap(section->map, section->rows);
        section->map = NULL;
    }
}

// Cria um mapa mínimo (3x3, todo aberto) usado apenas como último recurso,
// caso não seja possível carregar nem criar o mapa padrão.
int CreateFallbackMap(int ***outMap, int *outRows, int *outCols)
{
    int rows = 3;
    int cols = 3;
    int **map = (int **)malloc(rows * sizeof(int *));
    if (map == NULL) return 0;

    for (int i = 0; i < rows; i++)
    {
        map[i] = (int *)malloc(cols * sizeof(int));
        if (map[i] == NULL)
        {
            for (int k = 0; k < i; k++) free(map[k]);
            free(map);
            return 0;
        }
        for (int j = 0; j < cols; j++)
            map[i][j] = 0;
    }

    *outMap = map;
    *outRows = rows;
    *outCols = cols;
    return 1;
}

/* Carrega até 4 seções de mapa do arquivo "mapa.txt".
Formato com múltiplas seções: para cada seção, um cabeçalho
"id linhas colunas" seguido da matriz de 0s e 1s.
Formato antigo (compatibilidade): apenas "linhas colunas" + matriz única. */
int LoadMapSections(const char *filename, MapSection sections[], int maxSections, int *outCount)
{
    FILE *file = fopen(filename, "r");
    if (file == NULL)
    {
        return 0;
    }

    int count = 0;
    rewind(file);
    int firstToken = 0;
    if (fscanf(file, "%d", &firstToken) != 1)
    {
        fclose(file);
        return 0;
    }

    rewind(file);

    // Se o primeiro número do arquivo for de 1 a 4, assumimos que é um "id"
    // de seção (formato novo, com múltiplas fases no mesmo arquivo).
    if (firstToken >= 1 && firstToken <= 4)
    {
        while (count < maxSections)
        {
            int id = 0;
            if (fscanf(file, "%d", &id) != 1)
                break;

            if (id < 1 || id > 4)
                break;

            int rows = 0, cols = 0;
            if (fscanf(file, "%d %d", &rows, &cols) != 2)
                break;

            int **map = NULL;
            if (!AllocateMap(rows, cols, &map))
            {
                for (int i = 0; i < count; i++) FreeMapSection(&sections[i]);
                fclose(file);
                return 0;
            }

            if (!ReadMapMatrix(file, rows, cols, map))
            {
                FreeMap(map, rows);
                for (int i = 0; i < count; i++) FreeMapSection(&sections[i]);
                fclose(file);
                return 0;
            }

            sections[count].id = id;
            sections[count].rows = rows;
            sections[count].cols = cols;
            sections[count].map = map;
            count++;
        }
    }
    else
    {
        // Formato antigo: apenas uma seção, sem cabeçalho de id.
        int rows = 0, cols = 0;
        if (fscanf(file, "%d %d", &rows, &cols) != 2)
        {
            fclose(file);
            return 0;
        }

        int **map = NULL;
        if (!AllocateMap(rows, cols, &map))
        {
            fclose(file);
            return 0;
        }

        if (!ReadMapMatrix(file, rows, cols, map))
        {
            FreeMap(map, rows);
            fclose(file);
            return 0;
        }

        sections[0].id = 1;
        sections[0].rows = rows;
        sections[0].cols = cols;
        sections[0].map = map;
        count = 1;
    }

    fclose(file);
    *outCount = count;
    return count > 0;
}

// Libera todas as seções de mapa carregadas.
void FreeMapSections(MapSection sections[], int count)
{
    for (int i = 0; i < count; i++)
        FreeMapSection(&sections[i]);
}

// Mantido por compatibilidade: carrega apenas a primeira seção do arquivo.
int LoadMap(const char *filename, int ***outMap, int *outRows, int *outCols)
{
    MapSection sections[4];
    int count = 0;
    if (!LoadMapSections(filename, sections, 4, &count))
        return 0;

    *outMap = sections[0].map;
    *outRows = sections[0].rows;
    *outCols = sections[0].cols;

    for (int i = 1; i < count; i++)
        FreeMapSection(&sections[i]);

    return 1;
}

// Libera a memória de uma matriz de mapa alocada dinamicamente.
void FreeMap(int **map, int rows)
{
    for (int i = 0; i < rows; i++)
        free(map[i]);
    free(map);
}

// Salva uma matriz de mapa em arquivo texto (linhas colunas + matriz).
int SaveMap(const char *filename, int **map, int rows, int cols)
{
    FILE *file = fopen(filename, "w");
    if (file == NULL)
    {
        return 0;
    }

    fprintf(file, "%d %d\n", rows, cols);
    for (int i = 0; i < rows; i++)
    {
        for (int j = 0; j < cols; j++)
        {
            fprintf(file, "%d", map[i][j]);
            if (j < cols - 1) fprintf(file, " ");
        }
        fprintf(file, "\n");
    }

    fclose(file);
    return 1;
}

// Cria o mapa padrão (12x16) usado quando não existe mapa.txt ainda.
int CreateDefaultMap(int ***outMap, int *outRows, int *outCols)
{
    static const int defaultMatrix[12][16] = {
        {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1},
        {1, 1, 1, 1, 0, 0, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1},
        {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1},
        {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}
    };

    int rows = 12, cols = 16;

    int **map = (int **)malloc(rows * sizeof(int *));
    if (map == NULL)
    {
        return 0;
    }

    for (int i = 0; i < rows; i++)
    {
        map[i] = (int *)malloc(cols * sizeof(int));
        if (map[i] == NULL)
        {
            for (int k = 0; k < i; k++) free(map[k]);
            free(map);
            return 0;
        }
        for (int j = 0; j < cols; j++)
            map[i][j] = defaultMatrix[i][j];
    }

    *outMap = map;
    *outRows = rows;
    *outCols = cols;
    return 1;
}
/* ---------------------------------------------------------------------------
Recorde e placar (leitura e escrita em arquivo)
------------------------------------------------------------------------- */

// Lê o recorde salvo em highscore.txt (0 se o arquivo não existir).
int LoadHighscore(const char *filename)
{
    FILE *file = fopen(filename, "r");
    if (file == NULL) return 0;

    int highscore = 0;
    if (fscanf(file, "%d", &highscore) != 1) highscore = 0;

    fclose(file);
    return highscore;
}

// Atualiza o highscore.txt somente se a pontuação atual for maior que a salva.
void SaveHighscoreIfBetter(const char *filename, int score)
{
    int current = LoadHighscore(filename);
    if (score > current)
    {
        FILE *file = fopen(filename, "w");
        if (file != NULL)
        {
            fprintf(file, "%d\n", score);
            fclose(file);
        }
    }
}

// Carrega o placar (nome + pontuação) do arquivo leaderboard.txt.
int LoadLeaderboard(const char *filename, LeaderboardEntry entries[], int maxEntries, int *outCount)
{
    FILE *file = fopen(filename, "r");
    if (file == NULL)
    {
        *outCount = 0;
        return 0;
    }

    int count = 0;
    while (count < maxEntries && fscanf(file, "%31s %d", entries[count].name, &entries[count].score) == 2)
    {
        count++;
    }

    fclose(file);
    *outCount = count;
    return count;
}

/* Salva uma nova pontuação no placar.
Regra: cada nome só aparece uma vez no placar. Se o nome já existir,
a pontuação só é atualizada caso a nova seja MAIOR que a antiga.
Se o placar estiver cheio (MAX_LEADERBOARD_ENTRIES), o pior colocado
é substituído, caso a nova pontuação seja melhor. */
void SaveLeaderboard(const char *filename, const char *name, int score)
{
    LeaderboardEntry entries[MAX_LEADERBOARD_ENTRIES];
    int count = 0;
    LoadLeaderboard(filename, entries, MAX_LEADERBOARD_ENTRIES, &count);

    // Procura se esse nome já existe no placar (e remove duplicatas antigas,
    // caso o arquivo já tivesse sido salvo por uma versão anterior do jogo).
    int existingIndex = -1;
    for (int i = 0; i < count; i++)
    {
        if (strcmp(entries[i].name, name) == 0)
        {
            if (existingIndex < 0)
            {
                existingIndex = i;
            }
            else
            {
                for (int j = i; j < count - 1; j++)
                    entries[j] = entries[j + 1];
                count--;
                i--;
            }
        }
    }

    if (existingIndex >= 0)
    {
        // Nome já está no placar: só atualiza se bateu o próprio recorde.
        if (score <= entries[existingIndex].score)
            return;
        entries[existingIndex].score = score;
    }
    else if (count < MAX_LEADERBOARD_ENTRIES)
    {
        strcpy(entries[count].name, name);
        entries[count].score = score;
        count++;
    }
    else
    {
        // Placar cheio: substitui o pior colocado, se a nova pontuação for maior.
        int worstIndex = 0;
        for (int i = 1; i < count; i++)
        {
            if (entries[i].score < entries[worstIndex].score)
                worstIndex = i;
        }
        if (score > entries[worstIndex].score)
        {
            strcpy(entries[worstIndex].name, name);
            entries[worstIndex].score = score;
        }
        else
        {
            return;
        }
    }

    // Ordena por pontuação decrescente (bubble sort simples, poucos itens).
    for (int i = 0; i < count - 1; i++)
    {
        for (int j = i + 1; j < count; j++)
        {
            if (entries[j].score > entries[i].score)
            {
                LeaderboardEntry tmp = entries[i];
                entries[i] = entries[j];
                entries[j] = tmp;
            }
        }
    }

    FILE *file = fopen(filename, "w");
    if (file != NULL)
    {
        for (int i = 0; i < count; i++)
            fprintf(file, "%s %d\n", entries[i].name, entries[i].score);
        fclose(file);
    }
}

// Captura o texto digitado pelo jogador na tela de "fim de jogo" e salva
// no placar quando ENTER é pressionado.
void HandleNameInput(GameState *state)
{
    int key = GetCharPressed();
    while (key > 0)
    {
        if (state->playerNameLength < 20 && key >= 32 && key <= 126)
        {
            state->playerName[state->playerNameLength++] = (char)key;
            state->playerName[state->playerNameLength] = '\0';
        }
        key = GetCharPressed();
    }

    if (IsKeyPressed(KEY_BACKSPACE) && state->playerNameLength > 0)
    {
        state->playerName[--state->playerNameLength] = '\0';
    }

    if (IsKeyPressed(KEY_ENTER))
    {
        if (state->playerNameLength <= 0)
            strcpy(state->playerName, "Jogador");
        SaveLeaderboard("leaderboard.txt", state->playerName, state->score);
        state->showLeaderboard = 1;
        state->awaitingNameInput = 0;
    }
}

// Normaliza um ângulo para o intervalo (-PI, PI], usado nos cálculos de raycasting.
float NormalizeAngle(float angle)
{
    while (angle > PI) angle -= 2 * PI;
    while (angle < -PI) angle += 2 * PI;
    return angle;
}

/* ---------------------------------------------------------------------------
Geração de inimigos
------------------------------------------------------------------------- */

/* Faz uma busca em largura (BFS / flood fill) a partir da posição do jogador,
marcando quais tiles (linha,coluna) do mapa são realmente alcançáveis
andando por corredores abertos (valor 0). Isso é essencial para nunca
gerar um inimigo em uma sala isolada, atrás de uma parede sem acesso,
onde ele ficaria impossível de alcançar/matar. */
static int *ComputeReachableTiles(int **map, int rows, int cols, int startRow, int startCol)
{
    int *visited = (int *)calloc((size_t)rows * cols, sizeof(int));
    if (visited == NULL) return NULL;

    if (startRow < 0 || startRow >= rows || startCol < 0 || startCol >= cols)
        return visited;
    if (map[startRow][startCol] != 0)
        return visited;

    int *queueRow = (int *)malloc((size_t)rows * cols * sizeof(int));
    int *queueCol = (int *)malloc((size_t)rows * cols * sizeof(int));
    if (queueRow == NULL || queueCol == NULL)
    {
        free(queueRow);
        free(queueCol);
        return visited;
    }

    int head = 0, tail = 0;
    queueRow[tail] = startRow;
    queueCol[tail] = startCol;
    tail++;
    visited[startRow * cols + startCol] = 1;

    int dr[4] = {-1, 1, 0, 0};
    int dc[4] = {0, 0, -1, 1};

    while (head < tail)
    {
        int r = queueRow[head];
        int c = queueCol[head];
        head++;

        for (int d = 0; d < 4; d++)
        {
            int nr = r + dr[d];
            int nc = c + dc[d];
            if (nr < 0 || nr >= rows || nc < 0 || nc >= cols) continue;
            if (map[nr][nc] != 0) continue;
            if (visited[nr * cols + nc]) continue;

            visited[nr * cols + nc] = 1;
            queueRow[tail] = nr;
            queueCol[tail] = nc;
            tail++;
        }
    }

    free(queueRow);
    free(queueCol);
    return visited;
}

/* Gera até "count" inimigos em posições válidas do mapa.
Estratégia: em vez de sortear posições aleatórias e torcer para que sejam
válidas (o que pode falhar silenciosamente ou gerar inimigos presos),
primeiro monta a lista COMPLETA de tiles candidatos (abertos, alcançáveis
a partir do jogador via BFS, e longe o suficiente dele) e sorteia direto
dessa lista (Fisher-Yates). Assim é garantido que todo inimigo nasce em
um lugar que o jogador consegue alcançar e, portanto, matar. */
void SpawnEnemies(Enemy enemies[], int count, int **map, int rows, int cols, Player player)
{
    if (rows < 5 || cols < 5) return;

    int startRow = (int)(player.y / TILE_SIZE);
    int startCol = (int)(player.x / TILE_SIZE);
    int *reachable = ComputeReachableTiles(map, rows, cols, startRow, startCol);
    if (reachable == NULL) return;

    typedef struct { int row; int col; } TileCoord;
    TileCoord *candidates = (TileCoord *)malloc((size_t)rows * cols * sizeof(TileCoord));
    if (candidates == NULL)
    {
        free(reachable);
        return;
    }

    // Monta a lista de todas as posições válidas do mapa.
    int candidateCount = 0;
    for (int row = 0; row < rows; row++)
    {
        for (int col = 0; col < cols; col++)
        {
            if (map[row][col] != 0) continue;
            if (!reachable[row * cols + col]) continue;

            float x = col * TILE_SIZE + TILE_SIZE / 2.0f;
            float y = row * TILE_SIZE + TILE_SIZE / 2.0f;
            float distToPlayer = sqrtf((x - player.x) * (x - player.x) + (y - player.y) * (y - player.y));
            if (distToPlayer < TILE_SIZE * 4) continue; // não nasce muito perto do jogador

            candidates[candidateCount].row = row;
            candidates[candidateCount].col = col;
            candidateCount++;
        }
    }

    if (candidateCount == 0)
    {
        free(candidates);
        free(reachable);
        for (int i = 0; i < count; i++)
            enemies[i].alive = 0;
        return;
    }

    // Embaralha os candidatos (Fisher-Yates) para poder simplesmente pegar
    // os primeiros "count" de forma aleatória e sem repetição.
    for (int i = candidateCount - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        TileCoord tmp = candidates[i];
        candidates[i] = candidates[j];
        candidates[j] = tmp;
    }

    int placed = 0;
    for (int i = 0; i < candidateCount && placed < count; i++)
    {
        enemies[placed].x = candidates[i].col * TILE_SIZE + TILE_SIZE / 2.0f;
        enemies[placed].y = candidates[i].row * TILE_SIZE + TILE_SIZE / 2.0f;
        enemies[placed].alive = 1;
        placed++;
    }

    // Qualquer slot de inimigo que sobrou (sem candidato suficiente) fica morto.
    for (int i = placed; i < count; i++)
        enemies[i].alive = 0;

    free(candidates);
    free(reachable);
}

/* ---------------------------------------------------------------------------
Atualização de jogador, inimigos e tiros
------------------------------------------------------------------------- */

void ResolvePlayerPenetration(Player *player, int **map, int rows, int cols);

// Move o jogador conforme as teclas WASD e gira a visão com as setas,
// verificando colisão com paredes eixo a eixo (permite "deslizar" nas quinas).
void UpdatePlayer(Player *player, int **map, int rows, int cols)
{
    float dx = 0, dy = 0;

    if (IsKeyDown(KEY_W)) { dx += cosf(player->angle); dy += sinf(player->angle); }
    if (IsKeyDown(KEY_S)) { dx -= cosf(player->angle); dy -= sinf(player->angle); }
    if (IsKeyDown(KEY_D)) { dx += cosf(player->angle + 90.0f * DEG2RAD); dy += sinf(player->angle + 90.0f * DEG2RAD); }
    if (IsKeyDown(KEY_A)) { dx += cosf(player->angle - 90.0f * DEG2RAD); dy += sinf(player->angle - 90.0f * DEG2RAD); }

    float newX = player->x + dx * SPEED;
    float newY = player->y + dy * SPEED;

    int tileRowAtualY = (int)(player->y / TILE_SIZE);
    int tileColAtualX = (int)(player->x / TILE_SIZE);

    // Testa movimento no eixo X, considerando o raio do jogador nas duas bordas.
    int tileColNewX1 = (int)((newX + PLAYER_RADIUS * (dx > 0 ? 1 : -1)) / TILE_SIZE);
    int tileColNewX2 = (int)((newX - PLAYER_RADIUS * (dx > 0 ? 1 : -1)) / TILE_SIZE);
    if (tileRowAtualY >= 0 && tileRowAtualY < rows &&
        tileColNewX1 >= 0 && tileColNewX1 < cols && tileColNewX2 >= 0 && tileColNewX2 < cols &&
        map[tileRowAtualY][tileColNewX1] == 0 &&
        map[tileRowAtualY][tileColNewX2] == 0)
    {
        player->x = newX;
    }

    // Testa movimento no eixo Y da mesma forma.
    int tileRowNewY1 = (int)((newY + PLAYER_RADIUS * (dy > 0 ? 1 : -1)) / TILE_SIZE);
    int tileRowNewY2 = (int)((newY - PLAYER_RADIUS * (dy > 0 ? 1 : -1)) / TILE_SIZE);
    if (tileColAtualX >= 0 && tileColAtualX < cols &&
        tileRowNewY1 >= 0 && tileRowNewY1 < rows && tileRowNewY2 >= 0 && tileRowNewY2 < rows &&
        map[tileRowNewY1][tileColAtualX] == 0 &&
        map[tileRowNewY2][tileColAtualX] == 0)
    {
        player->y = newY;
    }

    if (IsKeyDown(KEY_LEFT))  player->angle -= 3.0f * DEG2RAD;
    if (IsKeyDown(KEY_RIGHT)) player->angle += 3.0f * DEG2RAD;

    // Empurra o jogador para fora de qualquer parede em que ele tenha "afundado"
    // (proteção extra contra bugs de colisão em cantos/quinas).
    ResolvePlayerPenetration(player, map, rows, cols);
}

// Move cada inimigo vivo em direção ao jogador se estiver dentro do raio de
// detecção, respeitando colisão com paredes. Também aplica dano de contato
// quando um inimigo encosta no jogador.
void UpdateEnemies(Enemy enemies[], int count, Player *player, int **map, int rows, int cols)
{
    for (int i = 0; i < count; i++)
    {
        if (!enemies[i].alive) continue;

        float dx = player->x - enemies[i].x;
        float dy = player->y - enemies[i].y;
        float dist = sqrtf(dx * dx + dy * dy);

        if (dist < ENEMY_DETECT_RADIUS && dist > 1.0f)
        {
            float moveX = (dx / dist) * ENEMY_SPEED;
            float moveY = (dy / dist) * ENEMY_SPEED;

            float newX = enemies[i].x + moveX;
            float newY = enemies[i].y + moveY;

            int tileRow = (int)(newY / TILE_SIZE);
            int tileCol = (int)(newX / TILE_SIZE);

            if (tileRow >= 0 && tileRow < rows && tileCol >= 0 && tileCol < cols &&
                map[tileRow][tileCol] == 0)
            {
                enemies[i].x = newX;
                enemies[i].y = newY;
            }
        }

        float contactDist = sqrtf((player->x - enemies[i].x) * (player->x - enemies[i].x) +
                                   (player->y - enemies[i].y) * (player->y - enemies[i].y));
        if (contactDist < (PLAYER_RADIUS + ENEMY_RADIUS))
        {
            player->health -= 1;
            if (player->health < 0) player->health = 0;
        }
    }
}

// Dispara um tiro na direção atual do jogador, usando o primeiro slot livre
// do vetor de tiros (reaproveitamento de memória já alocada, sem malloc a cada tiro).
void FireShot(Shot shots[], int maxShots, Player player)
{
    for (int i = 0; i < maxShots; i++)
    {
        if (!shots[i].active)
        {
            shots[i].x = player.x;
            shots[i].y = player.y;
            shots[i].dx = cosf(player.angle);
            shots[i].dy = sinf(player.angle);
            shots[i].active = 1;
            break;
        }
    }
}

// Move todos os tiros ativos, desativando-os ao colidir com uma parede ou
// com um inimigo (nesse caso, mata o inimigo e soma pontos).
void UpdateShots(Shot shots[], int maxShots, Enemy enemies[], int enemyCount,
                  int **map, int rows, int cols, GameState *state)
{
    for (int i = 0; i < maxShots; i++)
    {
        if (!shots[i].active) continue;

        shots[i].x += shots[i].dx * SHOT_SPEED;
        shots[i].y += shots[i].dy * SHOT_SPEED;

        int tileRow = (int)(shots[i].y / TILE_SIZE);
        int tileCol = (int)(shots[i].x / TILE_SIZE);

        if (tileRow < 0 || tileRow >= rows || tileCol < 0 || tileCol >= cols || map[tileRow][tileCol] == 1)
        {
            shots[i].active = 0;
            continue;
        }

        for (int e = 0; e < enemyCount; e++)
        {
            if (!enemies[e].alive) continue;

            float dx = shots[i].x - enemies[e].x;
            float dy = shots[i].y - enemies[e].y;
            float dist = sqrtf(dx * dx + dy * dy);

            if (dist < (ENEMY_RADIUS + SHOT_RADIUS))
            {
                enemies[e].alive = 0;
                shots[i].active = 0;
                state->score += 100;
                state->enemiesAlive--;
                break;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Raycasting (motor "3D") e desenho
 * ------------------------------------------------------------------------- */

/* Lança NUM_RAYS raios em leque a partir do jogador, cobrindo o campo de
 * visão (FOV). Para cada raio, avança em pequenos passos até bater numa
 * parede (valor 1 no mapa) ou atingir a distância máxima, e guarda a
 * distância corrigida (fish-eye correction) usada depois para desenhar
 * as colunas de parede e os sprites na profundidade correta. */
float* CastRaysGetDistances(Player player, int **map, int rows, int cols)
{
    float *distances = (float *)malloc(NUM_RAYS * sizeof(float));
    if (distances == NULL) return NULL;

    for (int r = 0; r < NUM_RAYS; r++)
    {
        float rayAngle = player.angle - FOV / 2.0f + ((float)r / (NUM_RAYS - 1)) * FOV;

        float cosA = cosf(rayAngle);
        float sinA = sinf(rayAngle);

        float rayX = player.x;
        float rayY = player.y;

        float stepSize = 1.0f;
        float maxDist  = 1000.0f;
        float dist;

        for (dist = 0; dist < maxDist; dist += stepSize)
        {
            rayX = player.x + cosA * dist;
            rayY = player.y + sinA * dist;

            int tileX = (int)(rayX / TILE_SIZE);
            int tileY = (int)(rayY / TILE_SIZE);

            if (tileX < 0 || tileX >= cols || tileY < 0 || tileY >= rows || map[tileY][tileX] == 1)
            {
                break;
            }
        }

        // Corrige o efeito "olho de peixe" natural do raycasting em leque.
        float correctedDist = dist * cosf(rayAngle - player.angle);
        if (correctedDist < 1.0f) correctedDist = 1.0f;
        correctedDist = correctedDist * 0.95f + dist * 0.05f;

        distances[r] = correctedDist;
    }

    return distances;
}

// Desenha as colunas verticais de parede (ou textura) com base nas
// distâncias calculadas pelo raycasting, simulando profundidade em 3D.
void Draw3DWorld(float *distances, int screenWidth, int screenHeight)
{
    float columnWidth = (float)screenWidth / NUM_RAYS;

    for (int r = 0; r < NUM_RAYS; r++)
    {
        float dist = distances[r];
        if (dist <= 0) dist = 1;

        float maxHeight = screenHeight * 0.9f;
        float wallHeight = (maxHeight / (dist * 0.7f)) * 20.0f;
        if (wallHeight > screenHeight) wallHeight = screenHeight;

        int colorIntensity = (int)(255.0f * (1.0f - dist / 500.0f));
        if (colorIntensity < 50) colorIntensity = 50;
        if (colorIntensity > 255) colorIntensity = 255;

        Color wallColor = (Color){ colorIntensity, colorIntensity, colorIntensity, 255 };

        float xPos = r * columnWidth;
        float yPos = (screenHeight - wallHeight) / 2.0f;

        if (wallTextureLoaded)
        {
            Rectangle source = {
                0.0f,
                0.0f,
                (float)wallTexture.width,
                (float)wallTexture.height
            };
            Rectangle dest = {
                (float)xPos,
                (float)yPos,
                (float)(columnWidth + 1),
                (float)wallHeight
            };
            DrawTexturePro(wallTexture, source, dest, (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
        }
        else
        {
            DrawRectangle((int)xPos, (int)yPos, (int)(columnWidth + 1), (int)wallHeight, wallColor);
        }
    }
}

// Desenha um sprite (inimigo ou tiro) na posição correta da tela, projetando
// sua posição no mundo para a tela em 2D e checando se está atrás de uma parede.
void DrawSpriteAtWorldPos(float worldX, float worldY, float worldSize, Color color,
                           Texture2D tex, int texLoaded,
                           Player player, float *wallDistances, int screenWidth, int screenHeight)
{
    float dx = worldX - player.x;
    float dy = worldY - player.y;
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < 1.0f) dist = 1.0f;

    float angleToSprite = atan2f(dy, dx);
    float relativeAngle = NormalizeAngle(angleToSprite - player.angle);

    if (fabsf(relativeAngle) > FOV / 2.0f + 0.2f) return; // fora do campo de visão

    float correctedDist = dist * cosf(relativeAngle);
    if (correctedDist < 1.0f) correctedDist = 1.0f;

    float screenX = (screenWidth / 2.0f) + (relativeAngle / (FOV / 2.0f)) * (screenWidth / 2.0f);

    int rayIndex = (int)(((relativeAngle + FOV / 2.0f) / FOV) * (NUM_RAYS - 1));
    if (rayIndex < 0) rayIndex = 0;
    if (rayIndex >= NUM_RAYS) rayIndex = NUM_RAYS - 1;

    // Se a parede estiver mais perto que o sprite naquele raio, o sprite
    // está escondido atrás dela e não deve ser desenhado.
    if (correctedDist > wallDistances[rayIndex]) return;

    float size = (PROJECTION_SCALE / correctedDist) * (worldSize / TILE_SIZE);

    float destH = size;
    float destW = size * ((texLoaded && tex.height > 0) ? ((float)tex.width / (float)tex.height) : 1.0f);
    if (destW < 1.0f) destW = size;

    float centerX = screenX;
    float centerY = screenHeight / 2.0f;

    int destXi = (int)(centerX - destW / 2.0f);
    int destYi = (int)(centerY - destH / 2.0f);

    if (texLoaded && tex.id > 0)
    {
        Rectangle source = { 0.0f, 0.0f, (float)tex.width, (float)tex.height };
        Rectangle dest = { (float)destXi, (float)destYi, destW, destH };
        DrawTexturePro(tex, source, dest, (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
    }
    else
    {
        DrawRectangle(destXi, destYi, (int)destW, (int)destH, color);
    }
}

// Desenha todos os inimigos vivos e todos os tiros ativos como sprites.
void DrawSprites(Player player, Enemy enemies[], int enemyCount, Shot shots[], int shotCount,
                  float *wallDistances, int screenWidth, int screenHeight)
{
    for (int i = 0; i < enemyCount; i++)
    {
        if (enemies[i].alive)
            DrawSpriteAtWorldPos(enemies[i].x, enemies[i].y, ENEMY_WORLD_SIZE, MAROON,
                                  enemyTexture, enemyTextureLoaded,
                                  player, wallDistances, screenWidth, screenHeight);
    }

    for (int i = 0; i < shotCount; i++)
    {
        if (shots[i].active)
            DrawSpriteAtWorldPos(shots[i].x, shots[i].y, SHOT_WORLD_SIZE, YELLOW,
                                  shotTexture, shotTextureLoaded,
                                  player, wallDistances, screenWidth, screenHeight);
    }
}

// Desenha o minimapa no canto superior esquerdo: paredes, inimigos, tiros
// e o jogador com uma linha indicando a direção em que está olhando.
void Draw2DMapCorner(Player player, int **map, int rows, int cols,
                      Enemy enemies[], int enemyCount, Shot shots[], int shotCount)
{
    int minimapX = 10;
    int minimapY = 10;
    int minimapTileSize = 8;
    int minimapWidth = cols * minimapTileSize;
    int minimapHeight = rows * minimapTileSize;

    DrawRectangle(minimapX - 2, minimapY - 2, minimapWidth + 4, minimapHeight + 4, BLACK);

    for (int i = 0; i < rows; i++)
    {
        for (int j = 0; j < cols; j++)
        {
            int x = minimapX + j * minimapTileSize;
            int y = minimapY + i * minimapTileSize;

            if (map[i][j] == 1)
                DrawRectangle(x, y, minimapTileSize - 1, minimapTileSize - 1, DARKGRAY);
            else
                DrawRectangle(x, y, minimapTileSize - 1, minimapTileSize - 1, LIGHTGRAY);
        }
    }

    for (int i = 0; i < enemyCount; i++)
    {
        if (!enemies[i].alive) continue;
        int ex = minimapX + (int)((enemies[i].x / TILE_SIZE) * minimapTileSize);
        int ey = minimapY + (int)((enemies[i].y / TILE_SIZE) * minimapTileSize);
        DrawCircle(ex, ey, 3, MAROON);
    }

    for (int i = 0; i < shotCount; i++)
    {
        if (!shots[i].active) continue;
        int sx = minimapX + (int)((shots[i].x / TILE_SIZE) * minimapTileSize);
        int sy = minimapY + (int)((shots[i].y / TILE_SIZE) * minimapTileSize);
        DrawCircle(sx, sy, 1, YELLOW);
    }

    int playerMinimapX = minimapX + (int)((player.x / TILE_SIZE) * minimapTileSize);
    int playerMinimapY = minimapY + (int)((player.y / TILE_SIZE) * minimapTileSize);
    DrawCircle(playerMinimapX, playerMinimapY, 3, RED);

    float dirX = cosf(player.angle) * 15.0f;
    float dirY = sinf(player.angle) * 15.0f;
    DrawLine(playerMinimapX, playerMinimapY,
             playerMinimapX + (int)dirX, playerMinimapY + (int)dirY, GREEN);
}

// Desenha o painel de status (vida, munição, pontuação, etc.) e os controles.
void DrawHUD(Player player, GameState state, int highscore, int currentMapIndex, int mapCount, int currentCycle, int enemyMultiplier)
{
    // Painel principal do HUD - lado esquerdo
    DrawRectangle(6, 158, 280, 235, (Color){20, 20, 30, 210});
    DrawRectangleLines(6, 158, 280, 235, (Color){100, 150, 255, 255});

    // Título
    DrawText("STATUS", 16, 168, 22, (Color){100, 200, 255, 255});
    DrawLine(16, 192, 276, 192, (Color){100, 150, 255, 128});

    // Seção de vida
    DrawText("VIDA", 16, 200, 16, (Color){255, 100, 100, 255});
    int healthBarWidth = (int)((float)player.health / 100.0f * 160.0f);
    if (healthBarWidth < 0) healthBarWidth = 0;
    if (healthBarWidth > 160) healthBarWidth = 160;
    DrawRectangle(16, 222, 160, 16, (Color){60, 20, 20, 255});
    DrawRectangleLines(16, 222, 160, 16, (Color){150, 50, 50, 255});
    if (player.health > 50)
        DrawRectangle(18, 224, healthBarWidth - 2, 12, (Color){200, 50, 50, 255});
    else if (player.health > 20)
        DrawRectangle(18, 224, healthBarWidth - 2, 12, (Color){255, 150, 50, 255});
    else
        DrawRectangle(18, 224, healthBarWidth - 2, 12, (Color){255, 50, 50, 255});
    DrawText(TextFormat("%d%%", player.health), 180, 223, 14, WHITE);

    // Seção de munição
    DrawText("MUNICAO", 16, 244, 16, (Color){255, 200, 50, 255});
    int ammoBarWidth = (int)((float)state.ammo / state.maxAmmo * 160.0f);
    if (ammoBarWidth < 0) ammoBarWidth = 0;
    DrawRectangle(16, 266, 160, 16, (Color){60, 50, 20, 255});
    DrawRectangleLines(16, 266, 160, 16, (Color){200, 150, 50, 255});
    if (state.reloading)
        DrawRectangle(18, 268, ammoBarWidth - 2, 12, (Color){200, 100, 50, 255});
    else
        DrawRectangle(18, 268, ammoBarWidth - 2, 12, (Color){255, 200, 50, 255});
    DrawText(TextFormat("%d/%d", state.ammo, state.maxAmmo), 180, 265, 14, YELLOW);

    // Seção de informações gerais da partida
    DrawLine(16, 286, 276, 286, (Color){100, 150, 255, 128});
    DrawText(TextFormat("Inimigos: %d", state.enemiesAlive), 16, 294, 14, (Color){255, 100, 150, 255});
    DrawText(TextFormat("Mapa: %d/%d", currentMapIndex + 1, mapCount), 16, 312, 14, (Color){100, 255, 100, 255});
    DrawText(TextFormat("Ciclo: %d x%d", currentCycle + 1, enemyMultiplier), 16, 330, 14, (Color){255, 180, 100, 255});
    DrawText(TextFormat("Pontos: %d", state.score), 16, 348, 14, YELLOW);
    DrawText(TextFormat("Recorde: %d", highscore), 16, 366, 14, (Color){150, 200, 255, 255});

    // Canto superior direito - informações compactas
    DrawText(TextFormat("CICLO %d | x%d", currentCycle + 1, enemyMultiplier), 650, 10, 16, (Color){255, 180, 100, 255});
    DrawText(TextFormat("PONTOS: %d", state.score), 650, 32, 16, YELLOW);
    DrawText(TextFormat("RECORDE: %d", highscore), 650, 54, 16, (Color){150, 200, 255, 255});

    // Controles, no rodapé
    DrawText("WASD: mover | SETAS: girar | ESPACO: atirar", 10, 575, 14, (Color){180, 180, 180, 255});
    DrawText("R: recarregar | T: reiniciar", 10, 593, 14, (Color){180, 180, 180, 255});
}

/* ---------------------------------------------------------------------------
Preparação e controle de fases/ciclos
------------------------------------------------------------------------- */

/* Prepara uma fase específica: troca o mapa ativo para a seção indicada,
reposiciona o jogador, zera tiros, e gera os inimigos daquela fase.
A quantidade de inimigos cresce conforme g_enemyMultiplier, que aumenta
a cada ciclo completo (todas as 4 fases vencidas). */
void PrepareMap(int mapIndex, Player *player, Enemy enemies[], Shot shots[], GameState *state,
                int ***map, int *mapRows, int *mapCols)
{
    if (mapIndex < 0 || mapIndex >= g_mapSectionCount)
        mapIndex = 0;

    *map = g_mapSections[mapIndex].map;
    *mapRows = g_mapSections[mapIndex].rows;
    *mapCols = g_mapSections[mapIndex].cols;

    player->x = 150.0f;
    player->y = 150.0f;
    player->angle = -45.0f * DEG2RAD;
    player->health = 100;

    for (int i = 0; i < MAX_SHOTS; i++)
        shots[i].active = 0;

    for (int i = 0; i < MAX_ENEMIES; i++)
        enemies[i].alive = 0;

    int enemyCount = MAX_ENEMIES * g_enemyMultiplier / 6;
    if (enemyCount < 1) enemyCount = 1;
    if (enemyCount > MAX_ENEMIES) enemyCount = MAX_ENEMIES;
    SpawnEnemies(enemies, enemyCount, *map, *mapRows, *mapCols, *player);

    state->enemiesAlive = 0;
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (enemies[i].alive) state->enemiesAlive++;

    state->ammo = MAX_AMMO;
    state->maxAmmo = MAX_AMMO;
    state->reloading = 0;
    state->reloadTimer = 0.0f;
    state->shotCooldownTimer = 0.0f;
}

// Reinicia a run inteira (pontuação, ciclo, fase) e prepara a primeira fase.
void ResetRun(Player *player, Enemy enemies[], Shot shots[], GameState *state,
              int ***map, int *mapRows, int *mapCols)
{
    g_currentMapIndex = 0;
    g_currentCycle = 0;
    g_enemyMultiplier = 1;

    state->score = 0;
    state->gameOver = 0;
    state->gameWon = 0;
    state->mapCompleted = 0;
    state->awaitingNameInput = 0;
    state->showLeaderboard = 0;
    state->playerName[0] = '\0';
    state->playerNameLength = 0;

    PrepareMap(0, player, enemies, shots, state, map, mapRows, mapCols);
}

/* ---------------------------------------------------------------------------
 * Função principal
 * ------------------------------------------------------------------------- */
int main(void)
{
    srand((unsigned int)time(NULL));

    int **map = NULL;
    int mapRows = 0, mapCols = 0;

    // Tenta carregar o(s) mapa(s) do arquivo; se não existir, cria um mapa
    // padrão e o salva em disco para as próximas execuções.
    if (!LoadMapSections("mapa.txt", g_mapSections, 4, &g_mapSectionCount))
    {
        if (!CreateDefaultMap(&map, &mapRows, &mapCols))
        {
            if (!CreateFallbackMap(&map, &mapRows, &mapCols))
            {
                return 1;
            }
        }
        SaveMap("mapa.txt", map, mapRows, mapCols);
        g_mapSections[0].id = 1;
        g_mapSections[0].rows = mapRows;
        g_mapSections[0].cols = mapCols;
        g_mapSections[0].map = map;
        g_mapSectionCount = 1;
    }

    Player player = { 150.0f, 150.0f, -45.0f * DEG2RAD, 100 };

    Enemy enemies[MAX_ENEMIES];
    Shot shots[MAX_SHOTS];
    for (int i = 0; i < MAX_SHOTS; i++) shots[i].active = 0;

    GameState state = {0};
    state.ammo = MAX_AMMO;
    state.maxAmmo = MAX_AMMO;

    if (g_mapSectionCount > 0)
    {
        PrepareMap(0, &player, enemies, shots, &state, &map, &mapRows, &mapCols);
    }

    int highscore = LoadHighscore("highscore.txt");

    InitWindow(800, 600, "DOOM");
    SetTargetFPS(60);

    // Carrega as texturas dos sprites; se alguma falhar, o jogo usa retângulos
    // coloridos como fallback (ver *TextureLoaded nas funções de desenho).
    wallTexture = LoadTexture("assets/skins/parede.png");
    wallTextureLoaded = (wallTexture.id > 0);

    enemyTexture = LoadTexture("assets/skins/inimigo.webp");
    if (enemyTexture.id == 0)
    {
        enemyTexture = LoadTexture("assets/skins/inimigo.png");
    }
    enemyTextureLoaded = (enemyTexture.id > 0);

    shotTexture = LoadTexture("assets/skins/shot.png");
    if (shotTexture.id == 0)
    {
        shotTexture = LoadTexture("assets/skins/shot.webp");
    }
    shotTextureLoaded = (shotTexture.id > 0);

    /* -------------------------------------------------------------------
    Tela inicial ("pressione ENTER para começar"), implementada com
    um laço do-while: o corpo do laço (desenhar a tela) sempre roda
    pelo menos uma vez antes de checar a condição de saída.
    ------------------------------------------------------------------- */
    do
    {
        BeginDrawing();
        ClearBackground(BLACK);
        DrawText("DOOM", 330, 220, 50, RED);
        DrawText("Trabalho Pratico Final - ICC I - USP/EESC", 190, 290, 20, LIGHTGRAY);
        DrawText("Pressione ENTER para comecar", 230, 340, 22, YELLOW);
        DrawText("WASD: mover | SETAS: girar | ESPACO: atirar | R: recarregar", 90, 400, 16, GRAY);
        EndDrawing();
    } while (!IsKeyPressed(KEY_ENTER) && !WindowShouldClose());

    // Laço principal do jogo.
    while (!WindowShouldClose())
    {
        if (state.awaitingNameInput)
        {
            // Jogador está digitando o nome para salvar no placar.
            HandleNameInput(&state);
        }
        else if (state.gameOver)
        {
            // Tela de "fim de jogo": espera o jogador reiniciar (T) ou
            // decidir salvar seu nome no placar (ENTER).
            if (IsKeyPressed(KEY_T))
            {
                ResetRun(&player, enemies, shots, &state, &map, &mapRows, &mapCols);
                highscore = LoadHighscore("highscore.txt");
            }
            else if (IsKeyPressed(KEY_ENTER))
            {
                state.awaitingNameInput = 1;
                state.playerNameLength = 0;
                state.playerName[0] = '\0';
            }
        }
        else
        {
            // Jogo em andamento: atualiza jogador, inimigos, tiros e munição.
            UpdatePlayer(&player, map, mapRows, mapCols);
            UpdateEnemies(enemies, MAX_ENEMIES, &player, map, mapRows, mapCols);

            state.shotCooldownTimer -= GetFrameTime();
            if (state.reloading)
            {
                state.reloadTimer -= GetFrameTime();
                if (state.reloadTimer <= 0.0f)
                {
                    state.ammo = state.maxAmmo;
                    state.reloading = 0;
                    state.reloadTimer = 0.0f;
                }
            }

            if (IsKeyPressed(KEY_R) && !state.reloading && state.ammo < state.maxAmmo)
            {
                state.reloading = 1;
                state.reloadTimer = RELOAD_TIME;
            }

            if (IsKeyPressed(KEY_SPACE) && state.shotCooldownTimer <= 0 && !state.reloading && state.ammo > 0)
            {
                FireShot(shots, MAX_SHOTS, player);
                state.ammo--;
                state.shotCooldownTimer = SHOT_COOLDOWN;
            }

            UpdateShots(shots, MAX_SHOTS, enemies, MAX_ENEMIES, map, mapRows, mapCols, &state);

            if (player.health <= 0)
            {
                // Jogador morreu: registra highscore e vai para a tela de fim de jogo.
                state.gameOver = 1;
                state.awaitingNameInput = 0;
                state.showLeaderboard = 0;
                state.playerNameLength = 0;
                state.playerName[0] = '\0';
                SaveHighscoreIfBetter("highscore.txt", state.score);
                highscore = LoadHighscore("highscore.txt");
            }
            else if (state.enemiesAlive <= 0)
            {
                // Todos os inimigos da fase foram eliminados: avança de fase
                // ou, se já era a última, inicia um novo ciclo mais difícil.
                state.mapCompleted = 1;
                if (g_currentMapIndex + 1 < g_mapSectionCount)
                {
                    g_currentMapIndex++;
                }
                else
                {
                    g_currentMapIndex = 0;
                    g_currentCycle++;
                    g_enemyMultiplier *= 2;
                    if (g_enemyMultiplier > MAX_ENEMIES)
                        g_enemyMultiplier = MAX_ENEMIES;
                }

                PrepareMap(g_currentMapIndex, &player, enemies, shots, &state, &map, &mapRows, &mapCols);
            }
        }

        // ---------------------- Desenho do frame ----------------------
        BeginDrawing();
        ClearBackground(BLACK);

        float *distances = CastRaysGetDistances(player, map, mapRows, mapCols);
        if (distances != NULL)
        {
            Draw3DWorld(distances, 800, 600);
            DrawSprites(player, enemies, MAX_ENEMIES, shots, MAX_SHOTS, distances, 800, 600);
            free(distances);
        }

        Draw2DMapCorner(player, map, mapRows, mapCols, enemies, MAX_ENEMIES, shots, MAX_SHOTS);
        DrawHUD(player, state, highscore, g_currentMapIndex, g_mapSectionCount, g_currentCycle, g_enemyMultiplier);

        if (state.awaitingNameInput)
        {
            DrawRectangle(0, 150, 800, 300, (Color){0,0,0,220});
            DrawText("FIM DE JOGO", 250, 200, 40, RED);
            DrawText("Digite seu nome e pressione ENTER", 200, 250, 20, WHITE);
            DrawText(state.playerName, 300, 285, 24, YELLOW);
            DrawRectangle(290, 280, 220, 2, YELLOW);

            LeaderboardEntry entries[MAX_LEADERBOARD_ENTRIES];
            int count = 0;
            LoadLeaderboard("leaderboard.txt", entries, MAX_LEADERBOARD_ENTRIES, &count);
            DrawText("PLACAR", 330, 320, 24, SKYBLUE);
            for (int i = 0; i < count && i < 5; i++)
            {
                DrawText(TextFormat("%d. %s - %d", i + 1, entries[i].name, entries[i].score), 240, 350 + i * 24, 20, WHITE);
            }
        }
        else if (state.gameOver)
        {
            DrawRectangle(0, 220, 800, 130, (Color){0,0,0,220});
            DrawText("VOCE MORREU", 250, 235, 40, RED);
            DrawText(TextFormat("Pontuacao final: %d", state.score), 260, 285, 24, WHITE);
            DrawText("ENTER para nome | T para reiniciar", 215, 320, 24, YELLOW);
        }
        else if (state.gameWon)
        {
            DrawRectangle(0, 250, 800, 100, (Color){0,0,0,200});
            DrawText("VOCE VENCEU!", 260, 270, 40, GREEN);
            DrawText(TextFormat("Pontuacao final: %d", state.score), 280, 315, 20, WHITE);
        }

        EndDrawing();
    }

    // Salva o nome no placar caso a janela seja fechada durante a digitação.
    if (state.awaitingNameInput && state.playerNameLength > 0)
    {
        SaveLeaderboard("leaderboard.txt", state.playerName, state.score);
    }

    if (wallTextureLoaded)
        UnloadTexture(wallTexture);
    if (enemyTextureLoaded)
        UnloadTexture(enemyTexture);
    if (shotTextureLoaded)
        UnloadTexture(shotTexture);

    CloseWindow();
    FreeMap(map, mapRows);
    FreeMapSections(g_mapSections, g_mapSectionCount);

    return 0;
}

/* Empurra o jogador para fora de qualquer parede em que seu círculo de
colisão esteja penetrando, comparando a distância até o ponto mais
próximo de cada tile de parede vizinha. Isso evita que o jogador fique
"preso" ou atravesse paredes em situações de colisão em cantos. */
void ResolvePlayerPenetration(Player *player, int **map, int rows, int cols)
{
    int minRow = (int)floorf((player->y - PLAYER_RADIUS) / TILE_SIZE);
    int maxRow = (int)floorf((player->y + PLAYER_RADIUS) / TILE_SIZE);
    int minCol = (int)floorf((player->x - PLAYER_RADIUS) / TILE_SIZE);
    int maxCol = (int)floorf((player->x + PLAYER_RADIUS) / TILE_SIZE);

    if (minRow < 0) minRow = 0;
    if (minCol < 0) minCol = 0;
    if (maxRow >= rows) maxRow = rows - 1;
    if (maxCol >= cols) maxCol = cols - 1;

    for (int i = minRow; i <= maxRow; i++)
    {
        for (int j = minCol; j <= maxCol; j++)
        {
            if (map[i][j] != 1) continue;

            float tileLeft = j * TILE_SIZE;
            float tileTop  = i * TILE_SIZE;
            float tileRight = tileLeft + TILE_SIZE;
            float tileBottom = tileTop + TILE_SIZE;

            float nearestX = player->x;
            if (nearestX < tileLeft) nearestX = tileLeft;
            if (nearestX > tileRight) nearestX = tileRight;

            float nearestY = player->y;
            if (nearestY < tileTop) nearestY = tileTop;
            if (nearestY > tileBottom) nearestY = tileBottom;

            float dx = player->x - nearestX;
            float dy = player->y - nearestY;
            float dist = sqrtf(dx*dx + dy*dy);

            if (dist < PLAYER_RADIUS && dist > 0.0001f)
            {
                float overlap = PLAYER_RADIUS - dist;
                float nx = dx / dist;
                float ny = dy / dist;
                player->x += nx * overlap;
                player->y += ny * overlap;
            }
            else if (dist <= 0.0001f)
            {
                float centerX = tileLeft + TILE_SIZE * 0.5f;
                float centerY = tileTop  + TILE_SIZE * 0.5f;
                float ddx = player->x - centerX;
                float ddy = player->y - centerY;
                float d = sqrtf(ddx*ddx + ddy*ddy);
                if (d < 0.0001f)
                {
                    player->y -= PLAYER_RADIUS;
                }
                else
                {
                    float overlap = PLAYER_RADIUS + TILE_SIZE*0.5f - d;
                    if (overlap > 0)
                    {
                        float nx = ddx / d;
                        float ny = ddy / d;
                        player->x += nx * overlap;
                        player->y += ny * overlap;
                    }
                }
            }
        }
    }
}