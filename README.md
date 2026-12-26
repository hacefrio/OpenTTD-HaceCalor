# OpenTTD Subterráneo

Versión modificada de [OpenTTD](https://www.openttd.org) en la que se puede **construir bajo tierra a cualquier profundidad**: vías, estaciones, señales, calles, tranvías y puentes, también dentro de las montañas y bajo el mar. Además trae autopistas con peaje, ciudades que crecen según su transporte y levantan rascacielos, licitaciones, desafíos con medallas, diez rivales con personalidad, estadísticas y herramientas para construir más cómodo.

> Es un proyecto personal. No es una versión oficial de OpenTTD ni se envía al proyecto original.

![Corte lateral del subsuelo](docs/underground/img/corte-lateral.png)

## Índice

- [Cómo jugar](#cómo-jugar)
- [El subsuelo](#el-subsuelo)
- [Construir más cómodo](#construir-más-cómodo)
- [Estaciones y pasajeros](#estaciones-y-pasajeros)
- [Ciudades que crecen según su transporte](#ciudades-que-crecen-según-su-transporte)
- [Calles, peajes y tráfico](#calles-peajes-y-tráfico)
- [Órdenes y líneas](#órdenes-y-líneas)
- [Señales y trenes](#señales-y-trenes)
- [Contratos, desafíos, eventos y desgaste](#contratos-desafíos-eventos-y-desgaste)
- [Estadísticas y mapas](#estadísticas-y-mapas)
- [Inteligencia artificial y multijugador](#inteligencia-artificial-y-multijugador)
- [Rendimiento](#rendimiento)
- [Vehículos extra](#vehículos-extra)
- [Compilar y probar](#compilar-y-probar)
- [README original de OpenTTD](#openttd)

## Cómo jugar

1. Descarga el paquete `OpenTTD-Subterraneo.zip` y descomprímelo en cualquier carpeta.
2. Abre `openttd.exe`. Ya trae los gráficos libres OpenGFX.
3. Para tener sonido, descarga OpenSFX desde el juego: menú principal > "Contenido en línea".

Las partidas y la configuración se guardan en `Documentos\OpenTTD`, igual que en el OpenTTD normal. Hay una guía corta en [docs/underground/LEEME.txt](docs/underground/LEEME.txt).

### Dónde está cada cosa

Lo nuevo está en la barra principal, en el botón **"Mi red"** (el mapa con tres líneas de colores):

![Menú Mi red](docs/underground/img/mi-red.png)

| Dónde | Qué hay |
|---|---|
| **Mi red** | líneas, pasajeros esperando, mapa de líneas, precios de pasajes, trasbordos con otras empresas y concesiones; subsuelo y puentes, lista de obras y corte lateral; contratos, alertas y mantenimiento de vías; rivales; desafíos; opciones del mod |
| **Ventana de cada pueblo** | crecimiento, cobertura, población y destinos |
| **Gráficos** | todos los gráficos, el informe anual y las estadísticas |
| **Barras de vías, carreteras y tranvías** | rampas, niveles, y túnel y viaducto automáticos |
| **Ayuda (?)** | tutorial del subsuelo |

Si la ventana del juego es muy angosta, las opciones de "Mi red" aparecen en el menú del mapa.

**¿Primera vez?** Abre el menú de ayuda (?) > **"Tutorial del subsuelo"** (también está en la ventana del subsuelo). Son 12 pasos dentro de tu propia partida: detecta lo que vas haciendo y "Muéstrame" marca el botón que hay que usar.

## El subsuelo

![Superficie transparente](docs/underground/img/superficie-transparente.png)

Las barras normales de vías, carreteras y tranvías traen lo principal: **rampas** para subir y bajar, el **nivel** que ves con sus flechas y, en la de vías, **viaducto y túnel automáticos**.

![Puente con curvas a dos alturas](docs/underground/img/puente-curvas.png)

**Puentes con curvas y varias alturas:** sube con una rampa y construye en el aire igual que en el suelo, con curvas, diagonales, cruces y señales; los pilares se ponen solos. Desde la superficie puedes hacer clic en los trenes, estaciones y nombres que están en altura, y elegirlos para las órdenes. Abajo se ve el terreno oscurecido, y al construir se marca en azul dónde se puede y en rojo dónde no. Otra rampa cambia de altura o vuelve al suelo.

**Señales en los puentes:** elige la herramienta de señales y haz clic en la vía del viaducto, o arrastra por ella, sin salir de la vista de superficie. Los túneles, los puentes normales y las rampas también admiten señales, [con otras reglas](#señales-y-trenes).

Los puentes dejan sombra en el suelo, así se nota a qué altura van. En la pestaña **Construir** eliges el **estilo de tus viaductos**: hormigón, acero o ladrillo.

![Viaductos de acero y de ladrillo](docs/underground/img/estilos-viaducto.png)

**Autopistas:** en la barra de carreteras, **"Autopista"** (tecla H) construye de una vez dos calzadas de un solo sentido.
- Haz clic en el inicio, en los puntos por donde quieras que pase y dos veces en el final. Si partes o terminas en una calle, queda unida a ella.
- El juego busca el camino: hace las curvas y pasa con puentes sobre ríos, vías y calles. Antes de construir ves el dibujo, el largo y el costo.
- **"Enlace"** (tecla I) pone, sobre un tramo recto de tu autopista, un puente con entradas y salidas para los dos sentidos.
- Con Mayús solo ves el costo, y todo se deshace de una vez.

![Una autopista con un enlace y un cruce sobre el tren](docs/underground/img/autopista.png)

El botón **"Más..."** de esas barras abre la ventana **"Subsuelo y puentes"**, con todo lo demás. Tiene cuatro pestañas: **Ver**, **Construir**, **Copiar** y **Plan**; los niveles, Deshacer y el Tutorial están siempre a la vista.

![El subsuelo: tierra, roca y piedra oscura, con luz junto a las obras](docs/underground/img/subsuelo.png)

**Niveles y vista**
- Cada nivel de altura bajo el terreno se puede excavar, desde la cima de las montañas hasta 16 niveles bajo el mar.
- Solo ocupa memoria lo que excavas: la roca sin tocar no pesa.
- Para cambiar de nivel: botones Subir/Bajar, **Ctrl+U** y **Ctrl+Mayús+U**, o la barra de profundidad tipo ascensor (clic, arrastrar o rueda).
- Botones "Obras más arriba" y "Obras más abajo" para saltar a los niveles donde tienes construcciones.
- Colores bajo tierra:
  - café: tierra, en los primeros 3 niveles bajo el terreno;
  - gris: roca, hasta 8 niveles;
  - gris oscuro: piedra profunda;
  - más claro: roca iluminada, cerca de tus obras;
  - con rayas: hay pueblos, vías u otras construcciones encima, en la superficie;
  - negro: aire, porque a esa altura no hay tierra;
  - rojo: no se puede construir.
- Al pasar el ratón ves el nivel, qué hay, cuánta roca queda encima y por qué no se puede construir.
- **Niveles vecinos:** muestra en azul lo construido justo arriba y justo abajo.
- **Corte lateral:** el terreno de perfil, con tus túneles a su profundidad.
- **Superficie transparente:** la ciudad se ve tenue y debajo aparecen tus túneles, estaciones y cavernas.
- Túneles y cavernas tienen paredes y lámparas, las estaciones de metro tienen aspecto propio y los trenes llevan luz.
- **Túneles desde arriba:** marca en la superficie dónde tienes túneles debajo.
- Minimapa del subsuelo, y la cámara puede seguir a un tren de un nivel a otro.

**Construcción bajo tierra**
- Vías rectas, curvas y diagonales, desvíos, señales, depósitos, catenaria eléctrica y conversión de tipo de vía.
- Calles y tranvías, con rampas propias.
- Puentes dentro de las cavernas.
- **Entrada al subsuelo:** desde una ladera, el túnel entra recto al cerro; en terreno plano, la entrada baja un nivel.
- **Rampas** que suben o bajan un nivel siguiendo tu vía o calle, encadenadas como escalera, también en pendiente.
- **Excavar zona:** arrastra para abrir una caverna de una vez.
- **Túnel y viaducto automáticos,** con entradas, rampas y vía:
  - arrastra de A a B para uno recto;
  - o haz clic en varios puntos y otra vez en el último: el juego busca el camino entre ellos, con curvas, y esquiva lo que estorba;
  - antes de construir se ve en azul por dónde va. Ctrl lo hace más alto o más profundo, y Mayús muestra el costo.
- **Construcciones elevadas** sobre pilares: vías, calles y estaciones.
- **Pasajeros en los andenes del metro:** se ve más gente mientras más espera, para notar qué estación está llena.
- **Pozos de ventilación:** sin uno cerca, los trenes a vapor o diésel y los buses y camiones van a media velocidad.
- **Minas subterráneas:** yacimientos de carbón y mineral escondidos en la roca.
- **Lista de obras:** todas tus estaciones, rampas, depósitos y pozos bajo tierra, ordenados por nivel.

**Reglas**
- Tiene que quedar tierra encima de lo que construyes.
- Entre dos túneles, uno encima del otro, debe quedar un nivel de roca.
- Bajo ríos y el mar hay que dejar un nivel de roca, y excavar cuesta el triple. A 2 o 3 niveles bajo el agua puede haber filtraciones, que cuestan reparaciones.
- Excavar cuesta más cuanto más profundo, y todo lo subterráneo paga mantenimiento cada mes.

## Construir más cómodo

![Modo plan: vías y caminos en azul](docs/underground/img/plan.png)

- **Copiar y pegar secciones**, en el mismo nivel o en otro:
  - copia vías, señales, depósitos, caminos, rampas, estaciones, paradas y puentes;
  - botones **Girar** y **Espejo** antes de pegar;
  - **vista previa** bajo el ratón: en azul lo que cabe y en rojo lo que no;
  - Mayús+clic muestra el costo.
- **Plantillas:** guarda una sección con nombre y úsala en cualquier partida. Quedan en `Documentos\OpenTTD\plantillas`.
- **Deshacer (Ctrl+Z):** quita lo último que construiste y devuelve el 75 % de lo pagado.
  - Un pegado completo se deshace de una vez.
  - Guarda las últimas 30 acciones; no funciona en multijugador.
- **Rehacer (Ctrl+Y):** vuelve a construir lo último que deshiciste. Tampoco funciona en multijugador.
- **Modo plan:** lo que construyes queda dibujado en azul y no cuesta nada. Después "Construir plan" lo levanta todo (Mayús = ver el costo) y "Borrar plan" lo descarta.
  - sirve para vías, caminos, estaciones, paradas, depósitos, señales, puentes, túneles y rampas;
  - poner lo mismo otra vez lo quita, y la herramienta de demoler borra del plan.
- **Renovar vías:** arrastra un área para dejar como nuevas las vías gastadas. También se puede hacer [solo, cada mes](#contratos-desafíos-eventos-y-desgaste).

## Estaciones y pasajeros

- Estaciones de tren, bus y tranvía a cualquier profundidad.
- **Escaleras mecánicas:** a los pasajeros no les gusta bajar mucho, y las escaleras reducen ese efecto.
- **Pago por tramo:** si un viaje usa varios vehículos o empresas, cada una cobra su propio tramo cuando baja a los pasajeros o la carga, según lo que los hizo avanzar y su propio tiempo. Vale también entre tus vehículos. En "Mi red" > **"Trasbordos con otras empresas"** ves cuántos te trajo cada empresa y cuánto ganaste.
- **Precios de pasajes:** en "Mi red" > **"Precios de pasajes..."** cambias lo que cobras, entre 50 % y 300 % del precio normal por casilla.
  - Puedes fijarlo para todas tus líneas, por tipo de transporte o línea por línea. Manda siempre el más específico.
  - Si cobras menos viene más gente, y si cobras más, menos. Las líneas de otras empresas entre las mismas ciudades también cuentan.
  - Cuando varias empresas hacen el mismo viaje, la mitad de los pasajeros mira solo el precio; la otra mitad paga más por llegar antes. En un paradero común, quienes prefieren a la otra empresa la esperan unos 3 días y después suben al que haya.
  - La ventana muestra, por línea, al rival más barato y cuánta gente atraes. "Ganarle al rival" cobra 5 puntos menos que él.
  - Solo lo pagan los pasajeros; el correo y la carga siguen al precio normal.

![Precios de pasajes](docs/underground/img/precios.png)

- **Transbordo:** une con un pasillo dos estaciones cercanas, de distinto nivel o de la superficie. La carga pasa de una a otra, también con la distribución automática.
- **Estaciones comunes:** con el botón "Privada / Común" de la estación la abres a todas las empresas. Pueden usarla con todos sus vehículos, ampliarla, y unirle sus propias estaciones con un pasillo de transbordo, también si están bajo tierra o en viaducto. Si la vuelves privada, esos pasillos se cierran.
  - **Trenes:** pueden parar en cualquier andén de una estación común, sea de quien sea. Para llegar necesitan vías propias, o vías abiertas de otra empresa.
- **Paradas reservadas:** cada empresa decide si las paradas de bus y camión que construye son para todos o solo para sus vehículos, también dentro de una estación común o del paradero de un pueblo.
  - Al construir, elige "Todos" o "Solo yo". Después lo cambias con el botón "Reservadas" de la estación, o con Ctrl+clic en una parada para cambiar solo esa.
  - Los vehículos de otras empresas pasan de largo por una parada reservada, que se ve del color de su dueña. En un paradero de pueblo siempre queda al menos una parada para todos.
  - En las paradas que tú construiste no pagas tarifa, aunque la estación sea de otra empresa, y puedes quitarlas cuando quieras.
- **Paraderos comunes de los pueblos:** cada pueblo parte con un paradero propio en sus calles y construye más al crecer (hasta 5).
  - Cada uno trae una parada de buses para pasajeros y otra de camiones para correo y carga.
  - Cualquier empresa puede mandar sus vehículos y agregar paradas de bus, camión o tranvía.
  - Nadie puede cerrarlo. Una parte se puede quitar solo si no lo usan vehículos de otra empresa.
  - Los trenes y metros se conectan con un pasillo de transbordo; varias empresas pueden conectarse al mismo paradero.
- **Varios aeropuertos en una estación:** hasta 8, de cualquier tipo.
  - Construye uno pegado a la estación y se une solo; con Ctrl+clic eliges a qué estación unirlo.
  - Cada avión va al menos ocupado que le sirva, y los jets prefieren las pistas largas.
  - Se pueden quitar de a uno mientras los demás siguen funcionando.
  - Tienen que caber en el tamaño máximo de una estación (12 casillas). Para juntar aeropuertos grandes, sube "Máxima extensión de estaciones" en la configuración.
- Los pueblos cuentan las estaciones que tienen debajo para su valoración y su crecimiento.
- Los pueblos grandes piden un metro; la primera empresa que lo construye recibe una bonificación.
- **Destinos de pasajeros:** en la ventana del pueblo, adónde querrían ir sus habitantes y cuántos llevas.

## Ciudades que crecen según su transporte

![Una metrópolis con rascacielos](docs/underground/img/rascacielos.png)

Las ciudades crecen más rápido mientras mejor es su transporte, y al crecer cambian de categoría:

| Categoría | Habitantes | Qué construye | Qué pide para crecer rápido |
|---|---|---|---|
| Aldea | menos de 1.000 | casas bajas | una parada |
| Pueblo | desde 1.000 | edificios medianos | más destinos directos |
| Ciudad | desde 5.000 | edificios corporativos | más destinos directos |
| Gran ciudad | desde 10.000 | torres de departamentos y de vidrio | una estación de trenes |
| Metrópolis | desde 25.000 | torre mirador, rascacielos y centro financiero | metro o trenes en altura |

- **Nota del transporte, de 0 a 100:** suma los pasajeros llevados, los pueblos a los que se llega sin trasbordo y la nota de las estaciones. Los tacos graves en el centro restan. Cuenta el servicio de todas las empresas juntas.
- **Edificios altos junto a los trenes:** las torres y los rascacielos aparecen en el centro y cerca de las estaciones de tren y metro. Mientras más habitantes, más edificios altos.
- **Ventana de crecimiento:** en la ventana del pueblo, botón **"Crecimiento"**. Muestra cuánto falta para la próxima categoría, la nota por partes y qué ayudaría más.
- Funciona también en partidas ya empezadas. Se apaga en las opciones del mod; así vuelve a contar solo la cantidad de estaciones.

![Ventana de crecimiento](docs/underground/img/crecimiento.png)

## Calles, peajes y tráfico

![Mapa de tráfico](docs/underground/img/trafico.png)

**Ciudades en cuadrícula:** en las partidas nuevas, las calles de todas las ciudades siguen una cuadrícula de 3x3. Se puede cambiar antes de crear el mapa, en la opción "Patrón de carreteras para los nuevos municipios" de la configuración.

**Peajes**
- Se construyen en calles de tu empresa (tecla P en la barra de carreteras).
- Tres tarifas: autos, buses y camiones.
- La competencia rodea los peajes caros, y el pueblo se molesta si la tarifa es muy alta.
- Cada peaje tiene ventana propia y gráfico de recaudación.

**Vivir de la infraestructura**

Puedes ganar plata sin tener vehículos: construyes carreteras, vías y estaciones, y los demás pagan por usarlas.

- **Tarifa por usar estaciones:** cada vehículo ajeno paga al parar en tus estaciones comunes. Un tren, barco o avión paga más que un bus. Los paraderos de los pueblos son gratis.
- **Ventana de concesiones:** en "Mi red" > **"Concesiones: peajes y tarifas..."** ves cuánto deja cada obra, cuántos la usan, en cuántos años se paga y qué empresas te pagan más. Ahí mismo subes o bajas cada tarifa.
- **Finanzas con detalle:** los peajes, el uso de vías y estaciones, los contratos y el subsuelo tienen su propia línea, tanto lo que cobras como lo que pagas.
- **Los rivales hacen cuentas:** antes de usar un peaje, una estación o un aeropuerto ajeno miran si les conviene. También cobran por los suyos y ajustan la tarifa cada tres meses. Todavía no usan vías de tren ajenas.
- En partidas guardadas con versiones anteriores, las estaciones que ya eran comunes siguen gratis hasta que les pongas tarifa.

![Finanzas con detalle](docs/underground/img/finanzas.png)

**Tráfico**
- **Autos particulares:** cada mes la gente viaja dentro de su pueblo y hacia los pueblos grandes o cercanos.
  - Eligen el camino más rápido según la velocidad de la calle, los atascos y los peajes. Una buena carretera, un puente o un túnel que acorte el viaje atrae más autos.
  - Por no pagar un peaje con la tarifa normal aceptan un desvío de 5 a 15 casillas, según su apuro. Mientras más caro, más gente se queda en casa.
  - Se ven en las calles que estás mirando, también en los puentes en altura y bajo tierra. Son solo un dibujo: en "Mi red" > "Opciones del mod" eliges ninguno, algunos o muchos.
- **Tus carreteras sin cruces ajenos:** los pueblos ya no unen sus calles a la mitad de las carreteras de las empresas. En "Mi red" > "Opciones del mod" > "Cruces en carreteras de empresas" eliges si pueden hacerlo solo la dueña, otras empresas o todos. Las puntas quedan abiertas, para que dejes un tramo corto donde quieras una conexión.
- **Atascos:** con mucho tráfico en una calle, los vehículos van más lento.
- **Vías abiertas con tarifa:** otras empresas pueden usar tus vías pagando.

![Autos particulares en una calle en altura](docs/underground/img/autos.png)

## Órdenes y líneas

- Botón **"Ida y vuelta"**: 1, 2, 3 queda 1, 2, 3, 2.
- Botón **"Invertir"**: pone las órdenes al revés.
- **Ventana de líneas**, en el menú "Mi red":
  - **Repartir:** mantiene a los vehículos separados a la misma distancia;
  - **Agregar solos:** compra vehículos cuando se acumula carga;
  - **Frecuencia:** "un vehículo cada N días"; cada mes la línea agrega o vende vehículos para cumplirla.
- **Salidas programadas**, en la ventana de horario de un vehículo:

![Salidas programadas de una línea](docs/underground/img/salidas.png)

  - elige una estación de la lista y usa **"Salidas..."** para que salga un vehículo cada N días, uno por vez;
  - con **"Desfase..."** coordinas líneas: todas usan el mismo reloj, así que con igual intervalo una línea con desfase 2 siempre sale 2 días después que una con desfase 0;
  - la ventana muestra las próximas salidas y cuántos vehículos hacen falta;
  - el vehículo que llega un poco tarde sale igual; si llega muy tarde, espera la salida siguiente;
  - mientras espera, el vehículo ocupa el andén, así que conviene tener más de uno.
- **Pasajeros esperando por línea**, en el menú "Mi red" o con el botón "Esperando" de la ventana de líneas:

![Pasajeros esperando en cada línea](docs/underground/img/esperando.png)

  - a la izquierda, tus líneas, primero la que tiene más gente esperando;
  - a la derecha, las paradas de la línea elegida y cuántos la esperan en cada una;
  - los vehículos que hacen el mismo recorrido cuentan como una sola línea;
  - quien puede tomar cualquier vehículo cuenta en todas las líneas que pasan por esa parada.
- **Órdenes condicionales nuevas,** que miran la próxima estación de la lista:
  - **carga esperando:** por ejemplo, saltar a otra orden si hay más de 200 pasajeros;
  - **andenes o paradas libres:** para saltarse una estación llena, pon antes de ella un salto a la orden siguiente cuando los andenes libres sean 0.

## Señales y trenes

![Varios trenes a la vez en un puente con señales](docs/underground/img/senales-puente.png)

**Señales en túneles y puentes normales:** así caben varios trenes a la vez, uno detrás de otro.

- Con la herramienta de señales, haz clic en la boca por donde deben entrar los trenes. Otro clic cambia el sentido, y la herramienta de quitar las saca.
- También sirve en las rampas entre niveles. Para cambiarlas, el túnel o puente tiene que estar vacío.
- Quedan de un solo sentido. Para ida y vuelta, construye dos.
- Deja espacio para un tren completo después de la salida: cada tren espera adentro hasta tener la vía libre.

![Reglas de una señal](docs/underground/img/reglas.png)

**Reglas en las señales:** deciden qué trenes pasan por cada vía. En la ventana de señales, presiona **"Reglas"** y haz clic en una señal.

- Cada regla **prohíbe** el paso o hace que el tren lo **evite** si hay otro camino razonable.
- Puede depender de la carga, de si va vacío, de su próxima parada, grupo, largo o velocidad, o de si es de otra empresa.
- Hasta 8 por señal, y se copian de una señal a otra. Un punto naranja marca las señales con reglas.
- Sirven donde el tren puede elegir otro camino. Si se le prohíbe el único que hay, se pierde.

**Tren modelo:** en la ventana de grupos, "Elegir tren modelo" y clic en un tren. Los demás trenes del grupo se cambian a ese diseño cuando pasan por un depósito, y la ventana muestra cuántos faltan.

**Trenes más largos que el andén:** doble clic en una estación de las órdenes hasta que diga **"[carga por partes]"**. El tren avanza solo y va cargando el resto de los vagones.

## Contratos, desafíos, eventos y desgaste

![Contratos y eventos](docs/underground/img/contratos.png)

Ventana **"Contratos y eventos"**, en el menú "Mi red":

- **Contratos:** pueblos e industrias ofrecen "lleva N de carga en un año", con un premio en dinero y mejor valoración. Si no cumples, el pueblo se molesta. Son distintos de los subsidios.
- **Licitaciones:** de vez en cuando un pueblo quiere una **autopista** o un **tren de pasajeros** hasta otro pueblo, y dice cuánto paga como máximo.
  - Elígela y presiona "Ofertar...". Las ofertas son secretas: ves cuántas hay, pero no de cuánto. Gana la más barata, y tu buena fama en el pueblo cuenta hasta un 10 %.
  - Si ganas, recibes el 25 % de inmediato y el resto al terminar. Tienes unos dos años, más tiempo si es lejos.
  - Si no terminas a tiempo, devuelves el anticipo y pagas un 10 % de multa.
  - Lo que construyes queda tuyo: puedes ponerle peaje. El avance se revisa una vez al mes.
  - Los rivales también ofertan y construyen lo que ganan.
- **Desafíos con medallas:** en "Mi red" > **"Desafíos..."** eliges una meta con plazo, en cualquier partida. Hay ocho:
  - vivir de los peajes sin tener vehículos;
  - llevar el metro a 10 pueblos más;
  - construir estaciones elevadas en 8;
  - terminar 3 licitaciones;
  - llevar 150.000 pasajeros;
  - hacer crecer un pueblo chico;
  - ser la empresa más valiosa;
  - ganar una suma sin deber nada.

  Ganas oro si lo logras en la mitad del tiempo, plata en tres cuartos y bronce si llegas justo. El juego recuerda tu mejor medalla de todas las partidas.

  ![Desafíos con medallas](docs/underground/img/desafios.png)

- **Eventos aleatorios**, cada uno con su noticia:
  - fiestas: el pueblo da el doble de pasajeros y correo;
  - turistas: 1,5 veces más pasajeros;
  - huelgas: la industria deja de producir;
  - bonanzas: la industria produce el doble.
- **Desgaste de vías:** con muchas pasadas de trenes, la vía hace que vayan a 3/4 de velocidad y después a la mitad. Se arregla con "Renovar vías".
- **Mantenimiento de vías** (menú "Mi red"): renueva solas las vías más gastadas cada mes, desde el desgaste que elijas y sin pasar del dinero máximo que fijes.
- **Panel de alertas** (menú "Mi red"): lista de los problemas actuales, con clic para ir a cada uno: vehículos accidentados, detenidos, perdidos, viejos o sin órdenes, estaciones llenas, líneas con pérdidas, vías gastadas y contratos por vencer.
- **Avisos inteligentes:**
  - vehículo detenido 20 días;
  - estación con mucha carga esperando;
  - línea con pérdidas 3 meses seguidos;
  - vías muy gastadas;
  - contrato por vencer.

Los eventos, el desgaste, los avisos y los paraderos nuevos de los pueblos se pueden apagar en "Mi red" > **"Opciones del mod"**.

**Años más largos:** en esa misma ventana, "Duración del año" hace el calendario 2, 4 u 8 veces más lento, o lo detiene. Los modelos nuevos llegan más tarde y los vehículos envejecen más lento. Los ingresos y costos siguen a su ritmo normal, por lo que las finanzas de la empresa muestran años más adelantados que el calendario.

## Estadísticas y mapas

![Mapa de líneas](docs/underground/img/metro.png)

- **Mapa de líneas:** plano de todas tus líneas en colores, con sus estaciones, generado solo.
  - "Esquema" lo ordena como un plano de metro; apagado, muestra las posiciones reales;
  - cada línea rodea las estaciones donde no para, y las que comparten camino van en paralelo;
  - la rueda acerca y el botón derecho mueve el mapa;
  - al dejar el ratón sobre una estación se ven sus líneas;
  - clic en una estación para ir a ella, clic en una línea para destacarla.
![Gráficos](docs/underground/img/graficos.png)

- **Mapa a pantalla completa:** aleja la vista con la rueda más allá del máximo, o elígelo en el menú del mapa. Al acercarte, o con doble clic, vas a ese lugar.
- **Gráficos más claros,** los del mod y los originales:
  - **Estilo:** líneas, líneas suaves, áreas, barras o torta.
  - **Valores exactos:** aparecen al pasar el ratón.
  - **Acercar:** con la rueda. Con Ctrl y la rueda se avanza o retrocede en el tiempo, y con doble clic se vuelve a ver todo.
  - **Comparar:** muestra los últimos 12 períodos sobre los 12 anteriores.
- **Gráficos nuevos:**
  - población (del mapa y de cada pueblo);
  - ganancia por línea;
  - tráfico de cada peaje.
- **Ventana de estadísticas:**
  - comparar empresas;
  - ingresos y gastos (de dónde sale la plata y en qué se gasta);
  - panel del subsuelo por nivel;
  - línea de tiempo con hitos;
  - ocupación de los vehículos.
- **Informe anual**, con noticia cada 2 de enero.
- **Exportar a Excel (CSV):** población, empresas, líneas, estaciones, ingresos e hitos.
- **Modos nuevos del minimapa:**
  - tráfico de calles;
  - pasajeros;
  - ganancias por estación;
  - estaciones saturadas;
  - atascos de trenes y vehículos de carretera.

## Inteligencia artificial y multijugador

**Diez rivales con personalidad.** Cada uno tiene su nombre, presidente, color y manera de jugar:

| Rival | Cómo juega |
|---|---|
| **El Metro** | pocas líneas, profundas y en las ciudades grandes; donde los pueblos son chicos parte con buses |
| **Buses Baratos** | llena los pueblos de buses y crece rápido |
| **El Carguero** | carbón, petróleo y fábricas, en tren y camión; nada de pasajeros |
| **La Aerolínea** | une ciudades lejanas en avión y agranda sus aeropuertos |
| **El Puentero** | trenes en viaducto, por encima del mar y los valles |
| **El Tiburón** | se mete donde tú ya estás y quiere todos los contratos |
| **La Conectora** | une con buses todos los pueblos del mapa, uno tras otro |
| **El Expreso** | líneas de tren muy largas por la superficie: una sola que va sumando ciudades |
| **El Interurbano** | buses directos entre ciudades lejanas, por las carreteras y autopistas de cualquiera |
| **El Concesionario** | autopistas y puentes con peaje; vive de los autos y de los buses de los demás |

![Ventana de rivales](docs/underground/img/rivales.png)

- **Cómo jugar contra ellos:** en "Mi red" > **"Rivales..."** eliges el personaje y la dificultad, y presionas "Que juegue". Ahí mismo puedes ver cuánto vale cada empresa o sacarla del juego.
- **En partidas nuevas:** elige en esa ventana cuántos rivales quieres. Cada uno será un personaje distinto mientras queden libres.
- **Precios:** cada uno cobra a su manera y revisa sus pasajes cada tres meses, según la gente que espera y lo que cobran los demás. El Tiburón intenta cobrar menos que el más barato.
- **Conexiones:** prefieren los paraderos donde ya paran otras empresas, también la tuya, para pasarse pasajeros.
- **Buses de larga distancia:** El Interurbano, y de vez en cuando Buses Baratos, El Tiburón y La Conectora, unen ciudades a entre 90 y 350 casillas. Usan las carreteras que ya existen, también tus autopistas, y pagan tus peajes si les sale a cuenta. Si no hay camino, lo construyen de pueblo en pueblo.
- **Peajes que compiten:** El Concesionario construye donde muchos autos ahorrarían tiempo, y solo si la obra se paga en unos 12 años. Cada tres meses ajusta sus peajes, y si hay una caseta tuya cerca, cobra menos que tú, sin bajar del 60 % del peaje normal. En las licitaciones de autopistas oferta casi al costo, porque después gana con los autos.
- **Cuidan la plata:** cuentan lo que cuesta mantener cada túnel o viaducto antes de abrir otro, y si están por quebrar cierran la línea que más pierde.
- **Menos buses y más grandes:** compran otro bus solo si los que tienen van llenos, venden los que andan medio vacíos y cambian los chicos cuando sale un modelo más grande. Mueven a la misma gente con menos vehículos.
- **Límite de vehículos:** en "Opciones del mod" puedes elegir cuántos buses y camiones tiene como máximo cada rival. Viene sin límite. Con uno, venden los que menos ganan; ayuda si el juego se pone lento en partidas largas.
- **Estaciones de intercambio:** abren a todos sus aeropuertos y estaciones de tren, metro y viaducto. Los unen con un pasillo al paradero del pueblo o, si queda lejos, les construyen paradas y ponen buses hasta el centro. Otros rivales mandan ahí sus buses, comparten aeropuertos, y agregan paradas donde los buses hacen fila. Tú también puedes usarlas.
- **Noticias:** el juego avisa cuando un rival abre una línea importante, y siempre que llega a una ciudad o industria donde tú tienes estaciones.
![Aeropuerto abierto con buses de tres empresas](docs/underground/img/intercambio.png)

- Todos son la misma IA, **MetroRival**. También se puede iniciar desde la consola: `start_ai MetroRival personality=6,difficulty=3`.
- Las IA pueden usar el subsuelo mediante la API de scripts. Incluye **MetroDemo**, una IA de ejemplo que construye un metro: abre la consola (tecla º o ~) y escribe `start_ai MetroDemo`.
- Las partidas en red funcionan si todos usan esta misma versión. Pegar y construir un plan van de a pocas piezas, así que las obras grandes tardan unos segundos en aparecer.

## Rendimiento

En partidas largas con muchos rivales, cada paso del juego usa cerca de un 40 % menos de procesador que antes. Está medido en tres partidas reales con 14 rivales, una de ellas con los vehículos extra. No se quitó nada del juego.

**Al avanzar rápido** la partida corre cerca de un 50 % más veloz. Cuando el juego no alcanza la velocidad pedida, dibuja 30 imágenes por segundo como mínimo y usa el tiempo que sobra para simular. A velocidad normal no cambia nada, salvo que el PC no dé abasto.

Con vehículos extra, el dibujo de cada vagón se recuerda y solo se vuelve a calcular cuando cambia algo que lo afecta, como la carga, la dirección o los colores.

Las partidas con vehículos extra también abren más rápido, porque sus archivos se leen en bloques grandes.

Si aun así va lento, lo que más ayuda es jugar con 6 a 8 rivales, poner el límite de buses y camiones por rival, y bajar el humo de los vehículos en las opciones del juego.

## Vehículos extra

El juego acepta los mismos vehículos (NewGRF) que OpenTTD y JGR. El paquete trae estos sets, probados con los túneles, los puentes en altura y los rivales:

| Set | Qué agrega | Licencia |
|---|---|---|
| **Iron Horse 4** | trenes de 1860 a 2020, alta velocidad, metro y vía angosta | GPL v2 |
| **2cc Trains In NML (Revival)** | trenes de todo el mundo; alternativa a Iron Horse | GPL v3 |
| **Timberwolf's UK Road Vehicles 3** | buses, camiones y tranvías | CC BY-SA 3.0 |
| **World Airliners Set** y **RAV8** | aviones de muchas épocas y aerolíneas | GPL v3 y GPL v2 |
| **Squid Ate FISH** | barcos | GPL v2 |

- **Para usarlos:** al crear una partida nueva presiona "Configuración de NewGRF", agrega los que quieras y genera el mapa. Hay más sets en "Contenido en línea", en el menú principal.
- **Reemplazan a los vehículos originales** del mismo tipo.
- **Elige un solo set de trenes.** Con Iron Horse los rivales construyen más trenes, porque las locomotoras cuestan menos.
- **No los cambies en una partida ya empezada:** puede dañarla.

## Compilar y probar

Se compila igual que OpenTTD (ver [COMPILING.md](./COMPILING.md)). En Windows se usó Visual Studio Build Tools 2022, CMake y vcpkg:

```
cmake --build build --config RelWithDebInfo --target openttd
```

El juego trae una prueba automática que se lanza desde la consola con `underground_test <escenario>`. Cada escenario construye y revisa una parte del mod:
- `route`, `levels`, `deep`, `slopes`, `road`, `bridge`, `midramp`, `autotunnel`, `viaduct`, `curvebridge`: subsuelo, rampas y túneles;
- `copypaste`, `features`: construcción, plan, deshacer, contratos, frecuencia, renovación de vías, alertas, mapa de líneas y tutorial;
- `toll`, `transfer`, `mine`, `sharedtracks`, `gameplay`: peajes, tarifas y paradas reservadas, pasillos, minas y reglas de juego;
- `demolish`, `stress`, `ai`, `verify`: demolición, carga pesada, IA y guardado;
- `autoroute`: túneles y viaductos con curvas, vista previa y rehacer;
- `platforms`: trenes de dos empresas en un mismo andén de una estación común;
- `engines`: cuántos vehículos hay a la venta con los NewGRF activos;
- `townstops`, `rival`, `rivals`: paraderos comunes de los pueblos, paradas reservadas, pago por tramo, precios de pasajes, y la IA rival y sus diez personajes jugando varios años;
- `towngrowth`, `townyears`: categorías, nota del transporte, edificios altos y población con el paso de los años;
- `highway`, `tenders`, `challenges`: autopistas y enlaces, licitaciones y desafíos;
- `orders`, `departures`, `parts`, `signalrules`, `tunnelsignals`, `airports`: órdenes, salidas programadas, carga por partes, señales y varios aeropuertos.

Hay tres pruebas más, con sus propios comandos:
- `ug_windows <rondas> <semilla>`: abre las ventanas del mod y hace clic en ellas mientras vende vehículos, borra estaciones y elimina empresas;
- `ug_speed <vehículos>`: mide cuánto tardan las ventanas y los cálculos en una partida grande;
- `ug_netplay <n>`: usa las funciones nuevas como jugador conectado a un servidor.

---

# OpenTTD

## Table of contents

- 1.0) [About](#10-about)
    - 1.1) [Downloading OpenTTD](#11-downloading-openttd)
    - 1.2) [OpenTTD gameplay manual](#12-openttd-gameplay-manual)
    - 1.3) [Supported platforms](#13-supported-platforms)
    - 1.4) [Installing and running OpenTTD](#14-installing-and-running-openttd)
    - 1.5) [Add-on content / mods](#15-add-on-content--mods)
    - 1.6) [OpenTTD directories](#16-openttd-directories)
    - 1.7) [Compiling OpenTTD](#17-compiling-openttd)
- 2.0) [Contact and community](#20-contact-and-community)
    - 2.1) [Multiplayer games](#21-multiplayer-games)
    - 2.2) [Contributing to OpenTTD](#22-contributing-to-openttd)
    - 2.3) [Reporting bugs](#23-reporting-bugs)
    - 2.4) [Translating](#24-translating)
- 3.0) [Licensing](#30-licensing)
- 4.0) [Credits](#40-credits)

## 1.0) About

OpenTTD is a transport simulation game based upon the popular game Transport Tycoon Deluxe, written by Chris Sawyer.
It attempts to mimic the original game as closely as possible while extending it with new features.

OpenTTD is licensed under the GNU General Public License version 2.0, but includes some 3rd party software under different licenses.
See the section ["Licensing"](#30-licensing) below for details.

## 1.1) Downloading OpenTTD

OpenTTD can be downloaded for free from the [official OpenTTD website](https://www.openttd.org/).

Both 'stable' and 'nightly' versions are available for download:

- most people should choose the 'stable' version, as this has been more extensively tested
- the 'nightly' version includes the latest changes and features, but may sometimes be less reliable

OpenTTD is also available on [Steam](https://store.steampowered.com/app/1536610/OpenTTD/), [GOG.com](https://www.gog.com/game/openttd), and the [Microsoft Store](https://www.microsoft.com/p/openttd-official/9ncjg5rvrr1c). On some platforms OpenTTD will be available via your OS package manager or a similar service.

## 1.2) OpenTTD gameplay manual

OpenTTD has a [community-maintained wiki](https://wiki.openttd.org/), including a gameplay manual and tips.

## 1.3) Supported platforms

OpenTTD has been ported to several platforms and operating systems.

The currently supported platforms are:

- Linux (SDL (OpenGL and non-OpenGL))
- macOS (universal) (Cocoa)
- Windows (Win32 GDI / OpenGL)

Other platforms may also work (in particular various BSD systems), but we don't actively test or maintain these.

### 1.3.1) Legacy support

Platforms, languages and compilers change.
We'll keep support going on old platforms as long as someone is interested in supporting them, except where it means the project can't move forward to keep up with language and compiler features.

We guarantee that every revision of OpenTTD will be able to load savegames from every older revision (excepting where the savegame is corrupt).
Please report a bug if you find a save that doesn't load.

## 1.4) Installing and running OpenTTD

OpenTTD is usually straightforward to install, but for more help the wiki [includes an installation guide](https://wiki.openttd.org/en/Manual/Installation).

OpenTTD needs some additional graphics and sound files to run.

For some platforms these will be downloaded during the installation process if required.

For some platforms, you will need to refer to [the installation guide](https://wiki.openttd.org/en/Manual/Installation).

### 1.4.1) Free graphics and sound files

The free data files, split into OpenGFX for graphics, OpenSFX for sounds and
OpenMSX for music can be found at:

- [OpenGFX](https://www.openttd.org/downloads/opengfx-releases/latest)
- [OpenSFX](https://www.openttd.org/downloads/opensfx-releases/latest)
- [OpenMSX](https://www.openttd.org/downloads/openmsx-releases/latest)

Please follow the readme of these packages about the installation procedure.
The Windows installer can optionally download and install these packages.

### 1.4.2) Original Transport Tycoon Deluxe graphics and sound files

If you want to play with the original Transport Tycoon Deluxe data files you have to copy the data files from the CD-ROM into the baseset/ directory.
It does not matter whether you copy them from the DOS or Windows version of Transport Tycoon Deluxe.
The Windows install can optionally copy these files.

You need to copy the following files:
- sample.cat
- trg1r.grf or TRG1.GRF
- trgcr.grf or TRGC.GRF
- trghr.grf or TRGH.GRF
- trgir.grf or TRGI.GRF
- trgtr.grf or TRGT.GRF

### 1.4.3) Original Transport Tycoon Deluxe music

If you want the Transport Tycoon Deluxe music, copy the appropriate files from the original game into the baseset folder.
- TTD for Windows: All files in the gm/ folder (gm_tt00.gm up to gm_tt21.gm)
- TTD for DOS: The GM.CAT file
- Transport Tycoon Original: The GM.CAT file, but rename it to GM-TTO.CAT

## 1.5) Add-on content / mods

OpenTTD features multiple types of add-on content, which modify gameplay in different ways.

Most types of add-on content can be downloaded within OpenTTD via the 'Check Online Content' button in the main menu.

Add-on content can also be installed manually, but that's more complicated; the [OpenTTD wiki](https://wiki.openttd.org/) may offer help with that, or the [OpenTTD directory structure guide](./docs/directory_structure.md).

### 1.5.1) Social Integration

OpenTTD has the ability to load plugins to integrate with Social Platforms like Steam, Discord, etc.

To enable such integration, the plugin for the specific platform has to be downloaded and stored in the `social_integration` folder.

See [OpenTTD's website](https://www.openttd.org), under Downloads, for what plugins are available.

### 1.6) OpenTTD directories

OpenTTD uses its own directory structure to store game data, add-on content etc.

For more information, see the [directory structure guide](./docs/directory_structure.md).

### 1.7) Compiling OpenTTD

If you want to compile OpenTTD from source, instructions can be found in [COMPILING.md](./COMPILING.md).

## 2.0) Contact and Community

'Official' channels

- [OpenTTD website](https://www.openttd.org)
- [OpenTTD official Discord](https://discord.gg/openttd)
- IRC chat using #openttd on irc.oftc.net [more info about our irc channel](https://wiki.openttd.org/en/Development/IRC%20channel)
- [OpenTTD on Github](https://github.com/OpenTTD/) for code repositories and for reporting issues
- [forum.openttd.org](https://forum.openttd.org/) - the primary community forum site for discussing OpenTTD and related games
- [OpenTTD wiki](https://wiki.openttd.org/) community-maintained wiki, including topics like gameplay guide, detailed explanation of some game mechanics, how to use add-on content (mods) and much more

'Unofficial' channels

- the OpenTTD wiki has a [page listing OpenTTD communities](https://wiki.openttd.org/en/Community/Community) including some in languages other than English


### 2.1) Multiplayer games

You can play OpenTTD with others, either cooperatively or competitively.

See the [multiplayer documentation](./docs/multiplayer.md) for more details.

### 2.2) Contributing to OpenTTD

We welcome contributors to OpenTTD.  More information for contributors can be found in [CONTRIBUTING.md](./CONTRIBUTING.md)

### 2.3) Reporting bugs

Good bug reports are very helpful.  We have a [guide to reporting bugs](./CONTRIBUTING.md#bug-reports) to help with this.

Desyncs in multiplayer are complex to debug and report (some software development skils are required).
Instructions can be found in [debugging and reporting desyncs](./docs/debugging_desyncs.md).

### 2.4) Translating

OpenTTD is translated into many languages.  Translations are added and updated via the [online translation tool](https://translator.openttd.org).

## 3.0) Licensing

OpenTTD is licensed under the GNU General Public License version 2.0.
For the complete license text, see the file '[COPYING.md](./COPYING.md)'.
This license applies to all files in this distribution, except as noted below.

The squirrel implementation in `src/3rdparty/squirrel` is licensed under the Zlib license.
See `src/3rdparty/squirrel/COPYRIGHT` for the complete license text.

The md5 implementation in `src/3rdparty/md5` is licensed under the Zlib license.
See the comments in the source files in `src/3rdparty/md5` for the complete license text.

The fmt implementation in `src/3rdparty/fmt` is licensed under the MIT license.
See `src/3rdparty/fmt/LICENSE.rst` for the complete license text.

The nlohmann json implementation in `src/3rdparty/nlohmann` is licensed under the MIT license.
See `src/3rdparty/nlohmann/LICENSE.MIT` for the complete license text.

The OpenGL API in `src/3rdparty/opengl` is licensed under the MIT license.
See `src/3rdparty/opengl/khrplatform.h` for the complete license text.

The catch2 implementation in `src/3rdparty/catch2` is licensed under the Boost Software License, Version 1.0.
See `src/3rdparty/catch2/LICENSE.txt` for the complete license text.

The icu scriptrun implementation in `src/3rdparty/icu` is licensed under the Unicode license.
See `src/3rdparty/icu/LICENSE` for the complete license text.

The monocypher implementation in `src/3rdparty/monocypher` is licensed under the 2-clause BSD and CC-0 license.
See `src/3rdparty/monocypher/LICENSE.md` for the complete license text.

The OpenTTD Social Integration API in `src/3rdparty/openttd_social_integration_api` is licensed under the MIT license.
See `src/3rdparty/openttd_social_integration_api/LICENSE` for the complete license text.

The atomic datatype support detection in `cmake/3rdparty/llvm/CheckAtomic.cmake` is licensed under the Apache 2.0 license.
See `cmake/3rdparty/llvm/LICENSE.txt` for the complete license text.

## 4.0) Credits

See [CREDITS.md](./CREDITS.md)
