<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512" shape-rendering="crispEdges">
  <title>Uplink</title>
  <desc>A remote terminal screen in pixels: bold chevron prompt, connection bar, and online status beacon.</desc>
  <!-- A 16 by 16 grid of 28 unit pixels inside 32..480. Each color is one path of rectangles,
       with a hairline stroke of its own so no seam shows between neighbors. -->
  <path fill="{{ icon_shadow }}" stroke="{{ icon_shadow }}" d="M60 452h392v28h-392z"/>
  <path fill="{{ icon_edge }}" stroke="{{ icon_edge }}" d="M32 60h448v28h-448zM32 88h28v336h-28zM452 88h28v336h-28zM32 424h448v28h-448z"/>
  <path fill="{{ icon_body }}" stroke="{{ icon_body }}" d="M60 88h392v336h-392z"/>
  <path fill="{{ icon_main }}" stroke="{{ icon_main }}" d="M116 144h56v28h-56zM144 172h56v28h-56zM172 200h56v28h-56zM200 228h56v56h-56zM172 284h56v28h-56zM144 312h56v28h-56zM116 340h56v28h-56z"/>
  <path fill="{{ icon_main_end }}" stroke="{{ icon_main_end }}" d="M256 340h140v28h-140z"/>
  <path fill="{{ icon_mark }}" stroke="{{ icon_mark }}" d="M340 144h56v56h-56z"/>
</svg>
