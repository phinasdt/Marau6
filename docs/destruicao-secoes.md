# Destruição localizada

Três paredes azuis protegem as áreas abertas da arena. Cada parede tem uma superfície contínua. O servidor usa o ponto em que o tiro acerta para memorizar pequenas áreas danificadas.

- Um impacto a até 20 cm do centro de uma área danificada acumula dano nessa área. Tiros mais distantes podem iniciar outra área.
- Cada área resiste a 100 pontos de dano. O rifle causa 25 por disparo, então quatro tiros próximos abrem um buraco irregular de cerca de 64 cm. Acertos parciais deixam marcas na parede.
- O disparo que abre o buraco termina na parede. Os seguintes podem atravessar a abertura, enquanto o entorno continua bloqueando tiros e movimento.
- Buracos próximos podem se unir. Uma abertura isolada é pequena demais para atravessar com o personagem. A colisão e a navegação dos bots acompanham a geometria restante.
- Quem entra depois recebe as marcas e os buracos existentes. Uma nova rodada restaura as paredes e aguarda a atualização da navegação antes de liberar a entrada.

Para conferir no jogo, dê três tiros próximos em uma parede azul e observe as marcas. No quarto tiro, confira a abertura. Atire pelo buraco e ao lado dele para comparar. Abra uma nova rodada e confira se a parede voltou a bloquear.
