Coloque aqui as imagens usadas como skins para paredes, inimigos e tiros.

Nomes esperados (modifique o código se quiser usar outros nomes):

- wall.png    -> textura das paredes (recomendado: 64x64, com alpha opcional)
- enemy.png   -> sprite do inimigo (recomendado: 64x64)
- shot.png    -> sprite do projeteil (recomendado: 16x16)

Exemplo: assets/skins/wall.png

Como usar no código:
- Carregue as imagens com `LoadTexture("assets/skins/wall.png")` e desenhe nos trechos relevantes.
- Atualmente o render 3D usa cores sólidas; você pode substituir `DrawRectangle` por `DrawTexturePro` nas funções `Draw3DWorld` e `DrawSpriteAtWorldPos`.
