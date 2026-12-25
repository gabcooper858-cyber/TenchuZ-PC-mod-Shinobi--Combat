Shinobi Combat — mod de combate e movimento para TenchuZ-PC

Plugin (ShinobiCombat.dll, configurado por mods/combat.ini) para o port nativo de Tenchu Z (Xbox 360) feito por recompilação estática (TenchuZ-PC, XenonRecomp). Ele não altera arquivos do jogo: escala números que o jogo já calcula, troca estados do jogador e desenha alguns elementos na tela.

Traga o seu próprio jogo. Este repositório não contém código, assets nem binários do jogo.

Proposta

Dar ao Tenchu Z um combate e uma movimentação mais fluidos, com referências de mecânica a Sekiro, sem reescrever o jogo:

Defesa e perry responsivos: bloquear com LT, desviar (deflect) numa janela de 0,2 s (12 frames).
Movimento mais ágil: corrida, pulo, controle no ar e gravidade ajustáveis.
Gancho (grappling hook) em um toque duplo de LB, com retícula na tela, no chão e no ar.
Câmera de ombro e mira com zoom, em vez da primeira pessoa, com caminhada lenta ao mirar.
Conforto: espiada pela porta no botão Y, bolinha branca no alvo do lock-on, atualizador dentro do jogo.

Tudo pode ser ligado e desligado no combat.ini (enabled = false desliga o mod inteiro).

O que já está implementado
Combate
Recurso	Estado
Multiplicadores de dano (dado x1,35 / recebido x1,25) e de dano de guarda	pronto
Bloqueio só com LT (block_on_lt, atraso de 90 ms para não conflitar com LT + A, o pulo alto)	pronto
Deflect / perry: janela de 200 ms contada a partir do estado de guarda (deflect_from_guard)	pronto, em ajuste
Sistema de postura (barras, quebra de guarda)	removido de propósito (posture_system = false), mantém-se o medidor de guarda do jogo
Guarda mais rápida / cortar atordoamento (guard_fast, guard_cancel_stun)	existe, desligado (atrapalhava o pulo alto)
Lock-on: alvo próprio do plugin, troca de alvo com o analógico direito, bolinha branca no alvo	pronto, bolinha em calibração
Movimento e física

Os números abaixo vêm de engenharia reversa do default.xex (ver docs/PHYSICS_NOTES.md):

Mudança	Padrão
Velocidade de corrida (run_speed)	x1,30
Altura do pulo (jump_height, escala a altura H da tabela de pulos)	x1,20
Controle no ar (air_control)	0,6
Gravidade (gravity, escala a queda)	x1,0
Altura de queda que causa tropeço no pouso (landing_stagger_height)	1400
Velocidade e alcance do gancho (grapple_speed, grapple_range)	x1,6 / x1,5
Zip do gancho nativo (hook_native_speed)	1500 u/s
Fim do gancho: sem arremesso e sem pulinho (hook_fling, hook_coast desligados)	v44
Agachar fixo no L3	removido (L3 volta a ser do jogo)

Modelo de física resumido: cada ator tem um vetor de deslocamento por quadro; a colisão remove a parte do movimento que entra na parede. O pulo é uma parábola (altura H, tempo T por linha da tabela). A queda começa a 397 u/s. Detalhes em docs/PHYSICS_NOTES.md e docs/COLLISION_NOTES.md.

Gancho
Toque duplo em LB lança o gancho; ponto escolhido por uma busca em leque de direções sobre o veredito do próprio jogo.
Retícula (anel e losango) na posição do ponto, com fade e indicação de distância.
Chão: zip nativo do jogo. Ar: zip nativo, com puxada própria como reserva (hook_own_air).
Recusa pontos de teto, chão e topo de telhado; botão Back reporta um marcador errado (log [hook-bad], banimento por região).
Reconhecimento por bordas (v54): os pontos são julgados por raios próprios (parede sem continuação acima, beiral que termina perto), em vez de listas de proibição.
Câmera e mira
Câmera de ombro (camera_shoulder_offset, camera_distance, camera_height).
Mira com zoom de ombro no lugar da primeira pessoa, andando devagar enquanto mira (aim_shoulder, aim_walk).
Espiada pela porta: toque curto em Y = encostar na parede; segurar Y = espiar (o R3 original continua funcionando).
Infraestrutura
Plugin DLL carregado pelo runtime (API em runtime/kernel/plugin_api.h), CI que compila a release, atualizador dentro do jogo.
Logs de depuração por categoria ([guard], [hit-stun], [hook-surface], [hook-miss], [ray], [lock]...).
Progresso estimado

Estimativas minhas, a partir do que foi implementado e do que o usuário relatou nos testes. Não são medições, e eu não testei nada dentro do jogo.

Área	Progresso
Base do plugin, ini, CI e atualizador	100%
Balanço de dano e guarda	90%
Movimento e física (corrida, pulo, ar, queda)	85%
Câmera de ombro e mira com zoom	85%
Espiada na porta (Y)	80%
Defesa e perry	75%
Gancho (lançar, zip, fim do gancho)	80%
Retícula e reconhecimento de pontos	55%
Lock-on (alvo, troca, bolinha)	65%
Tradução para português	piloto
Total do mod	~70%
O que falta / ideias
Retícula: calibrar o teste de borda (beirais, portões, paredes longas); árvores; paredes invisíveis de colisão; FOV real na projeção do marcador.
Gancho no chão: ainda espera ~2 s para sair do estado de lançamento (o relógio real do estado não foi achado; ver [hook-native] throw state discovery).
Perry: ajustar a "colisão" do perry (alcance do golpe) e a recuperação após golpe sofrido.
Combate: finalização (deathblow) quando a guarda do inimigo quebra, esquiva/contra (mikiri), agressividade de inimigos.
Código: dividir o plugin em módulos.
Opcional: Rich Presence (Discord), animação de caminhada ao mirar.
Instalação
Baixe a release do fork e extraia sobre a pasta do jogo.
Apague o mods/combat.ini para receber os padrões da versão (ele é recriado no primeiro início).
Se a versão mexeu no runtime, apague também %APPDATA%\TenchuZRecomp\tenchu_game.dll.
Para reportar problemas, envie o TenchuZ.log (e, se possível, vídeo ou captura de tela).
Controles (padrão)
Ação	Botão
Bloquear / perry	LT (perry: apertar logo antes do golpe)
Pulo alto	LT + A
Lançar o gancho	LB duas vezes
Encostar na parede	Y (toque curto)
Espiar pela porta	Y (segurar)
Marcador de gancho errado	Back (olhe o log)
Trocar alvo no lock-on	analógico direito para o lado
Documentação
docs/COMBAT_MOD.md: histórico por versão e chaves do ini.
docs/PHYSICS_NOTES.md: modelo de movimento, pulo, queda, gancho.
docs/COLLISION_NOTES.md: raios de colisão e superfícies.
docs/PLUGINS.md: API de plugins.
Créditos

Port base: TenchuZ-PC (8bitninja64), baseado em XenonRecomp. O mod é uma modificação de fãs, sem afiliação com os donos do jogo.
