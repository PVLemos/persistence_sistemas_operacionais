# Projetos de Persistencia

Implementacao em C dos dois projetos solicitados no enunciado:

1. Micro Sistema de Arquivos baseado em vsfs.
2. Gerenciador RAID-1 com inodes de metadados e log de transacao.

Os programas usam arquivos binarios para simular discos persistentes.

## Compilacao

Com `gcc`:

```sh
make
```

No Windows com PowerShell:

```powershell
.\build.ps1
```

Sem `make`, compile diretamente:

```sh
gcc -std=c11 -Wall -Wextra -pedantic -o vsfs src/vsfs.c
gcc -std=c11 -Wall -Wextra -pedantic -o raid1 src/raid1.c
```

No Windows, os executaveis podem ficar como `vsfs.exe` e `raid1.exe`.

## Projeto 1: Micro Sistema de Arquivos vsfs

Arquitetura implementada com blocos de 4 KB:

```text
[S | i | d | I | I | D | D | ... | D]
 S: Superbloco
 i: Inode Bitmap
 d: Data Bitmap
 I: Tabela de Inodes
 D: Regiao de Dados
```

Constantes principais:

- `BLOCK_SIZE`: 4096 bytes.
- `VSFS_MAGIC`: numero magico do superbloco.
- `MAX_INODES`: 128 inodes.
- `NUM_DATA_BLOCKS`: 256 blocos de dados.

Comandos:

```sh
./vsfs format disco.img
./vsfs create disco.img "conteudo em inode livre"
./vsfs write disco.img 0 "conteudo persistente"
./vsfs read disco.img 0
./vsfs stat disco.img 0
```

O comando `format` cria `disco.img`, grava o superbloco, zera os bitmaps e inicializa a tabela de inodes. O comando `create` localiza um inode livre automaticamente. O comando `write` grava em um inode especifico, liberando blocos antigos quando o inode ja estava em uso. Os dados sao vinculados pelo ponteiro direto e, quando necessario, por um bloco indireto com ponteiros para blocos adicionais.

## Projeto 2: RAID-1 com inodes e log

Arquitetura implementada:

```text
Escrita Logica
      |
      V
[ Log de Escrita ] inicia transacao
      |
  +---+---+
  |       |
disk0.bin disk1.bin
  |       |
  +---+---+
      |
[ Log de Escrita ] finaliza transacao
```

Arquivos gerados:

- `disk0.bin`: disco virtual 0.
- `disk1.bin`: disco virtual 1.
- `raid_meta.bin`: tabela de inodes de metadados.
- `raid.log`: log de transacao write-ahead.

Comandos:

```sh
./raid1 init disk0.bin disk1.bin raid_meta.bin raid.log
./raid1 write disk0.bin disk1.bin raid_meta.bin raid.log 0 "dados espelhados"
./raid1 read disk0.bin disk1.bin raid_meta.bin 0
./raid1 verify disk0.bin disk1.bin raid_meta.bin raid.log 0
./raid1 verify disk0.bin disk1.bin raid_meta.bin raid.log
```

A escrita logica so retorna sucesso depois que o bloco fisico correspondente foi gravado nos dois discos e os metadados do inode foram atualizados. Se o log indicar uma transacao pendente, `verify` reaplica a escrita nos dois discos, atualiza o inode e confirma a transacao. Sem o argumento de inode, `verify` percorre todos os inodes alocados.

Para demonstrar a correcao de divergencia:

```sh
./raid1 corrupt disk1.bin 0 "valor divergente"
./raid1 verify disk0.bin disk1.bin raid_meta.bin raid.log 0
```

## Limpeza

```sh
make clean
```
