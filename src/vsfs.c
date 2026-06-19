#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAMANHO_BLOCO 4096
#define MAGICO_VSFS 0x56534653
#define MAX_INODES 128
#define NUM_BLOCOS_DADOS 256
#define TIPO_INODE_LIVRE 0
#define TIPO_INODE_ARQUIVO 1
#define PONTEIROS_INDIRETOS (TAMANHO_BLOCO / (int)sizeof(int))

struct superbloco {
    int magico;
    int num_inodes;
    int num_blocos_dados;
};

struct inode {
    int tamanho;
    int tipo;
    int direto;
    int indireto;
};

static const int BLOCO_SUPERBLOCO = 0;
static const int BLOCO_BITMAP_INODES = 1;
static const int BLOCO_BITMAP_DADOS = 2;
static const int BLOCO_INICIO_TABELA_INODES = 3;

int get_inode_sector(int inumber, int inode_start_addr) {
    return ((inumber * (int)sizeof(struct inode)) + inode_start_addr) / 512;
}

static int blocos_tabela_inodes(void) {
    int bytes = MAX_INODES * (int)sizeof(struct inode);
    return (bytes + TAMANHO_BLOCO - 1) / TAMANHO_BLOCO;
}

static int bloco_inicio_regiao_dados(void) {
    return BLOCO_INICIO_TABELA_INODES + blocos_tabela_inodes();
}

static long deslocamento_bloco(int bloco_id) {
    return (long)bloco_id * TAMANHO_BLOCO;
}

static void encerrar_com_erro(const char *mensagem) {
    perror(mensagem);
    exit(EXIT_FAILURE);
}

static void validar_inode(int inumber) {
    if (inumber < 0 || inumber >= MAX_INODES) {
        fprintf(stderr, "inode fora do intervalo\n");
        exit(EXIT_FAILURE);
    }
}

static FILE *abrir_disco(const char *caminho, const char *modo) {
    FILE *disco = fopen(caminho, modo);
    if (!disco) {
        encerrar_com_erro(caminho);
    }
    return disco;
}

static void ler_bloco(FILE *disco, int bloco_id, void *buffer) {
    if (fseek(disco, deslocamento_bloco(bloco_id), SEEK_SET) != 0) {
        encerrar_com_erro("fseek");
    }
    if (fread(buffer, 1, TAMANHO_BLOCO, disco) != TAMANHO_BLOCO) {
        encerrar_com_erro("fread");
    }
}

static void gravar_bloco(FILE *disco, int bloco_id, const void *buffer) {
    if (fseek(disco, deslocamento_bloco(bloco_id), SEEK_SET) != 0) {
        encerrar_com_erro("fseek");
    }
    if (fwrite(buffer, 1, TAMANHO_BLOCO, disco) != TAMANHO_BLOCO) {
        encerrar_com_erro("fwrite");
    }
    fflush(disco);
}

static int bit_ativo(const unsigned char *bitmap, int indice) {
    return (bitmap[indice / 8] >> (indice % 8)) & 1;
}

static void definir_bit(unsigned char *bitmap, int indice, int valor) {
    if (valor) {
        bitmap[indice / 8] |= (unsigned char)(1u << (indice % 8));
    } else {
        bitmap[indice / 8] &= (unsigned char)~(1u << (indice % 8));
    }
}

static int localizar_bit_livre(const unsigned char *bitmap, int limite) {
    for (int i = 0; i < limite; i++) {
        if (!bit_ativo(bitmap, i)) {
            return i;
        }
    }
    return -1;
}

static int reservar_entrada_bitmap(unsigned char *bitmap, int limite) {
    int indice = localizar_bit_livre(bitmap, limite);
    if (indice >= 0) {
        definir_bit(bitmap, indice, 1);
    }
    return indice;
}

static int contar_bits_livres(const unsigned char *bitmap, int limite) {
    int total = 0;
    for (int i = 0; i < limite; i++) {
        if (!bit_ativo(bitmap, i)) {
            total++;
        }
    }
    return total;
}

static void ler_superbloco(FILE *disco, struct superbloco *sb) {
    unsigned char bloco[TAMANHO_BLOCO];
    ler_bloco(disco, BLOCO_SUPERBLOCO, bloco);
    memcpy(sb, bloco, sizeof(*sb));

    if (sb->magico != MAGICO_VSFS) {
        fprintf(stderr, "disco invalido: numero magico incorreto\n");
        exit(EXIT_FAILURE);
    }
}

static void gravar_superbloco(FILE *disco) {
    unsigned char bloco[TAMANHO_BLOCO] = {0};
    struct superbloco sb = {MAGICO_VSFS, MAX_INODES, NUM_BLOCOS_DADOS};

    memcpy(bloco, &sb, sizeof(sb));
    gravar_bloco(disco, BLOCO_SUPERBLOCO, bloco);
}

static long deslocamento_inode(int inumber) {
    return deslocamento_bloco(BLOCO_INICIO_TABELA_INODES) +
           (long)inumber * (long)sizeof(struct inode);
}

static void ler_inode(FILE *disco, int inumber, struct inode *no) {
    validar_inode(inumber);

    if (fseek(disco, deslocamento_inode(inumber), SEEK_SET) != 0) {
        encerrar_com_erro("fseek");
    }
    if (fread(no, sizeof(*no), 1, disco) != 1) {
        encerrar_com_erro("fread inode");
    }
}

static void gravar_inode(FILE *disco, int inumber, const struct inode *no) {
    validar_inode(inumber);

    if (fseek(disco, deslocamento_inode(inumber), SEEK_SET) != 0) {
        encerrar_com_erro("fseek");
    }
    if (fwrite(no, sizeof(*no), 1, disco) != 1) {
        encerrar_com_erro("fwrite inode");
    }
    fflush(disco);
}

static void inicializar_tabela_inodes(FILE *disco) {
    struct inode vazio = {0, TIPO_INODE_LIVRE, -1, -1};

    for (int i = 0; i < MAX_INODES; i++) {
        gravar_inode(disco, i, &vazio);
    }
}

static void formatar_disco(const char *caminho) {
    FILE *disco = abrir_disco(caminho, "wb+");
    int total_blocos = bloco_inicio_regiao_dados() + NUM_BLOCOS_DADOS;
    unsigned char vazio[TAMANHO_BLOCO] = {0};

    for (int i = 0; i < total_blocos; i++) {
        gravar_bloco(disco, i, vazio);
    }

    gravar_superbloco(disco);
    inicializar_tabela_inodes(disco);
    fclose(disco);

    printf("formatado: %s (%d blocos de %d bytes)\n", caminho, total_blocos, TAMANHO_BLOCO);
}

static int bloco_dados_valido(const struct superbloco *sb, int bloco) {
    return bloco >= 0 && bloco < sb->num_blocos_dados;
}

static void liberar_blocos_inode(FILE *disco, const struct superbloco *sb,
                                 unsigned char *bitmap_dados, const struct inode *no) {
    if (no->tipo != TIPO_INODE_ARQUIVO) {
        return;
    }

    if (bloco_dados_valido(sb, no->direto)) {
        definir_bit(bitmap_dados, no->direto, 0);
    }

    if (bloco_dados_valido(sb, no->indireto)) {
        int ponteiros[PONTEIROS_INDIRETOS];

        ler_bloco(disco, bloco_inicio_regiao_dados() + no->indireto, ponteiros);
        for (int i = 0; i < PONTEIROS_INDIRETOS; i++) {
            if (bloco_dados_valido(sb, ponteiros[i])) {
                definir_bit(bitmap_dados, ponteiros[i], 0);
            }
        }
        definir_bit(bitmap_dados, no->indireto, 0);
    }
}

static int criar_inode(unsigned char *bitmap_inodes, int inode_solicitado, int limite) {
    int inumber = inode_solicitado;

    if (inumber < 0) {
        inumber = localizar_bit_livre(bitmap_inodes, limite);
    }

    if (inumber < 0 || inumber >= limite) {
        fprintf(stderr, "inode fora do intervalo ou indisponivel\n");
        exit(EXIT_FAILURE);
    }

    definir_bit(bitmap_inodes, inumber, 1);
    return inumber;
}

static void inicializar_ponteiros_indiretos(int *ponteiros) {
    for (int i = 0; i < PONTEIROS_INDIRETOS; i++) {
        ponteiros[i] = -1;
    }
}

static int calcular_blocos_necessarios(size_t tamanho) {
    int blocos = (int)((tamanho + TAMANHO_BLOCO - 1) / TAMANHO_BLOCO);
    return blocos == 0 ? 1 : blocos;
}

static void exigir_espaco_livre(const struct superbloco *sb,
                                const unsigned char *bitmap_dados,
                                int blocos_arquivo) {
    int blocos_metadados = blocos_arquivo > 1 ? 1 : 0;
    int blocos_necessarios = blocos_arquivo + blocos_metadados;

    if (contar_bits_livres(bitmap_dados, sb->num_blocos_dados) < blocos_necessarios) {
        fprintf(stderr, "sem blocos de dados livres suficientes\n");
        exit(EXIT_FAILURE);
    }
}

static int reservar_bloco_dados(unsigned char *bitmap_dados, const struct superbloco *sb) {
    int bloco = reservar_entrada_bitmap(bitmap_dados, sb->num_blocos_dados);
    if (bloco < 0) {
        fprintf(stderr, "sem blocos de dados livres\n");
        exit(EXIT_FAILURE);
    }
    return bloco;
}

static void copiar_trecho_para_bloco(unsigned char *bloco, const char *texto,
                                     size_t tamanho, int indice_bloco) {
    size_t deslocamento = (size_t)indice_bloco * TAMANHO_BLOCO;
    size_t restante = tamanho > deslocamento ? tamanho - deslocamento : 0;
    size_t quantidade = restante > TAMANHO_BLOCO ? TAMANHO_BLOCO : restante;

    memset(bloco, 0, TAMANHO_BLOCO);
    if (quantidade > 0) {
        memcpy(bloco, texto + deslocamento, quantidade);
    }
}

static void gravar_dados_arquivo(FILE *disco, const struct superbloco *sb,
                                 unsigned char *bitmap_dados, struct inode *no,
                                 const char *texto, size_t tamanho) {
    int blocos_arquivo = calcular_blocos_necessarios(tamanho);
    int bloco_indireto = -1;
    int ponteiros_indiretos[PONTEIROS_INDIRETOS];
    unsigned char bloco_dados[TAMANHO_BLOCO];

    if (blocos_arquivo > 1 + PONTEIROS_INDIRETOS) {
        fprintf(stderr, "arquivo excede a capacidade dos ponteiros direto e indireto\n");
        exit(EXIT_FAILURE);
    }

    exigir_espaco_livre(sb, bitmap_dados, blocos_arquivo);
    inicializar_ponteiros_indiretos(ponteiros_indiretos);

    if (blocos_arquivo > 1) {
        bloco_indireto = reservar_bloco_dados(bitmap_dados, sb);
    }

    for (int i = 0; i < blocos_arquivo; i++) {
        int bloco_id = reservar_bloco_dados(bitmap_dados, sb);

        copiar_trecho_para_bloco(bloco_dados, texto, tamanho, i);
        gravar_bloco(disco, bloco_inicio_regiao_dados() + bloco_id, bloco_dados);

        if (i == 0) {
            no->direto = bloco_id;
        } else {
            ponteiros_indiretos[i - 1] = bloco_id;
        }
    }

    if (bloco_indireto >= 0) {
        gravar_bloco(disco, bloco_inicio_regiao_dados() + bloco_indireto, ponteiros_indiretos);
    }

    no->tamanho = (int)tamanho;
    no->tipo = TIPO_INODE_ARQUIVO;
    no->indireto = bloco_indireto;
}

static int gravar_arquivo_em_inode(const char *caminho, int inode_solicitado,
                                   const char *texto) {
    size_t tamanho = strlen(texto);
    FILE *disco = abrir_disco(caminho, "rb+");
    struct superbloco sb;
    unsigned char bitmap_inodes[TAMANHO_BLOCO];
    unsigned char bitmap_dados[TAMANHO_BLOCO];
    struct inode no = {0, TIPO_INODE_LIVRE, -1, -1};

    ler_superbloco(disco, &sb);
    ler_bloco(disco, BLOCO_BITMAP_INODES, bitmap_inodes);
    ler_bloco(disco, BLOCO_BITMAP_DADOS, bitmap_dados);

    if (inode_solicitado >= 0) {
        ler_inode(disco, inode_solicitado, &no);
        if (bit_ativo(bitmap_inodes, inode_solicitado)) {
            liberar_blocos_inode(disco, &sb, bitmap_dados, &no);
        }
    }

    int inumber = criar_inode(bitmap_inodes, inode_solicitado, sb.num_inodes);
    no.direto = -1;
    no.indireto = -1;

    gravar_dados_arquivo(disco, &sb, bitmap_dados, &no, texto, tamanho);
    gravar_bloco(disco, BLOCO_BITMAP_DADOS, bitmap_dados);
    gravar_bloco(disco, BLOCO_BITMAP_INODES, bitmap_inodes);
    gravar_inode(disco, inumber, &no);
    fclose(disco);

    printf("inode %d gravado: %d bytes, bloco direto %d, indireto %d\n",
           inumber, no.tamanho, no.direto, no.indireto);
    return inumber;
}

static void gravar_arquivo(const char *caminho, int inumber, const char *texto) {
    gravar_arquivo_em_inode(caminho, inumber, texto);
}

static void criar_arquivo_cmd(const char *caminho, const char *texto) {
    gravar_arquivo_em_inode(caminho, -1, texto);
}

static size_t bytes_para_ler(size_t restante) {
    return restante > TAMANHO_BLOCO ? TAMANHO_BLOCO : restante;
}

static void ler_arquivo(const char *caminho, int inumber) {
    FILE *disco = abrir_disco(caminho, "rb");
    struct superbloco sb;
    unsigned char bloco_dados[TAMANHO_BLOCO];
    struct inode no;
    int ponteiros_indiretos[PONTEIROS_INDIRETOS];

    ler_superbloco(disco, &sb);
    ler_inode(disco, inumber, &no);

    if (no.tipo != TIPO_INODE_ARQUIVO || !bloco_dados_valido(&sb, no.direto)) {
        fprintf(stderr, "inode nao contem arquivo regular\n");
        exit(EXIT_FAILURE);
    }

    size_t restante = (size_t)no.tamanho;
    ler_bloco(disco, bloco_inicio_regiao_dados() + no.direto, bloco_dados);
    fwrite(bloco_dados, 1, bytes_para_ler(restante), stdout);
    restante = restante > TAMANHO_BLOCO ? restante - TAMANHO_BLOCO : 0;

    if (restante > 0) {
        if (!bloco_dados_valido(&sb, no.indireto)) {
            fprintf(stderr, "inode sem bloco indireto valido\n");
            exit(EXIT_FAILURE);
        }

        ler_bloco(disco, bloco_inicio_regiao_dados() + no.indireto, ponteiros_indiretos);
        for (int i = 0; i < PONTEIROS_INDIRETOS && restante > 0; i++) {
            if (!bloco_dados_valido(&sb, ponteiros_indiretos[i])) {
                fprintf(stderr, "ponteiro indireto invalido\n");
                exit(EXIT_FAILURE);
            }

            ler_bloco(disco, bloco_inicio_regiao_dados() + ponteiros_indiretos[i], bloco_dados);
            fwrite(bloco_dados, 1, bytes_para_ler(restante), stdout);
            restante = restante > TAMANHO_BLOCO ? restante - TAMANHO_BLOCO : 0;
        }
    }

    putchar('\n');
    fclose(disco);
}

static void exibir_status_arquivo(const char *caminho, int inumber) {
    FILE *disco = abrir_disco(caminho, "rb");
    struct superbloco sb;
    struct inode no;

    ler_superbloco(disco, &sb);
    ler_inode(disco, inumber, &no);
    fclose(disco);

    printf("magic=0x%x\n", sb.magico);
    printf("num_inodes=%d\n", sb.num_inodes);
    printf("num_data_blocks=%d\n", sb.num_blocos_dados);
    printf("inode=%d size=%d type=%d direct=%d indirect=%d\n",
           inumber, no.tamanho, no.tipo, no.direto, no.indireto);
    printf("inode_sector=%d\n",
           get_inode_sector(inumber, BLOCO_INICIO_TABELA_INODES * TAMANHO_BLOCO));
}

static void mostrar_uso(const char *programa) {
    fprintf(stderr,
            "uso:\n"
            "  %s format <disco.img>\n"
            "  %s create <disco.img> <texto>\n"
            "  %s write <disco.img> <inode> <texto>\n"
            "  %s read <disco.img> <inode>\n"
            "  %s stat <disco.img> <inode>\n",
            programa, programa, programa, programa, programa);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        mostrar_uso(argv[0]);
    }

    if (strcmp(argv[1], "format") == 0 && argc == 3) {
        formatar_disco(argv[2]);
    } else if (strcmp(argv[1], "create") == 0 && argc == 4) {
        criar_arquivo_cmd(argv[2], argv[3]);
    } else if (strcmp(argv[1], "write") == 0 && argc == 5) {
        gravar_arquivo(argv[2], atoi(argv[3]), argv[4]);
    } else if (strcmp(argv[1], "read") == 0 && argc == 4) {
        ler_arquivo(argv[2], atoi(argv[3]));
    } else if (strcmp(argv[1], "stat") == 0 && argc == 4) {
        exibir_status_arquivo(argv[2], atoi(argv[3]));
    } else {
        mostrar_uso(argv[0]);
    }

    return 0;
}
