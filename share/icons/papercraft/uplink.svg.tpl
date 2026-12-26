<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Uplink</title>
  <desc>A tactile remote session console seen from the front: a stacked relay card peeking behind a dark console with a chevron prompt, connection bar, and online status beacon, each with a hard shadow.</desc>
  <defs>
    <linearGradient id="prompt" x1="0" y1="0" x2="1" y2="1">
      <stop stop-color="{{ icon_main }}"/>
      <stop offset="1" stop-color="{{ icon_main_end }}"/>
    </linearGradient>
  </defs>
  <g transform="translate(256 256) scale(1.2) translate(-256 -256)">
    <!-- Background relay card peeking out above. -->
    <rect x="112" y="74" width="288" height="120" rx="22" fill="{{ icon_main }}"/>
    <!-- Main remote console card with hard shadow. -->
    <rect x="76" y="106" width="360" height="314" rx="28" fill="{{ icon_shadow }}" transform="translate(0 10)"/>
    <rect x="76" y="106" width="360" height="314" rx="28" fill="{{ icon_body }}" stroke="{{ icon_edge }}" stroke-width="3"/>
    <!-- Top connection title bar and online status beacon. -->
    <rect x="114" y="142" width="136" height="18" rx="9" fill="{{ icon_ink }}" opacity=".45"/>
    <circle cx="382" cy="151" r="16" fill="{{ icon_shadow }}" transform="translate(0 5)"/>
    <circle cx="382" cy="151" r="16" fill="{{ icon_mark }}"/>
    <!-- Prompt chevron and link bar. -->
    <path d="M138 220L226 276L138 332" fill="none" stroke="{{ icon_shadow }}" stroke-width="34" stroke-linecap="round" stroke-linejoin="round" transform="translate(0 8)"/>
    <path d="M138 220L226 276L138 332" fill="none" stroke="url(#prompt)" stroke-width="34" stroke-linecap="round" stroke-linejoin="round"/>
    <rect x="258" y="314" width="114" height="32" rx="16" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <rect x="258" y="314" width="114" height="32" rx="16" fill="{{ icon_ink }}"/>
  </g>
</svg>
