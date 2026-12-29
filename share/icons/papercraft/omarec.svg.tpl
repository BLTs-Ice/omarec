<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Omarec</title>
  <defs>
    <linearGradient id="face" x1="0" y1="0" x2=".85" y2="1">
      <stop stop-color="{{ icon_main_end }}"/>
      <stop offset="1" stop-color="{{ icon_main }}"/>
    </linearGradient>
  </defs>
  <!-- A pocket recorder with a raised record key and a recessed display. -->
  <rect x="48" y="72" width="416" height="392" rx="68" fill="{{ icon_shadow }}"/>
  <rect x="48" y="56" width="416" height="392" rx="68" fill="url(#face)" stroke="{{ icon_edge }}" stroke-width="4"/>
  <path d="M92 112h128" stroke="{{ icon_shadow }}" stroke-width="16" stroke-linecap="round" opacity=".55"/>
  <circle cx="392" cy="114" r="29" fill="{{ icon_shadow }}"/>
  <circle cx="392" cy="108" r="27" fill="{{ icon_red }}" stroke="{{ icon_paper }}" stroke-width="6"/>
  <rect x="80" y="160" width="352" height="260" rx="36" fill="{{ icon_paper }}" opacity=".45"/>
  <rect x="80" y="152" width="352" height="260" rx="36" fill="{{ icon_shadow }}"/>
  <rect x="80" y="160" width="352" height="252" rx="36" fill="{{ icon_body }}"/>
  <g fill="{{ icon_main }}">
    <rect x="114" y="254" width="36" height="64" rx="9"/>
    <rect x="176" y="216" width="36" height="140" rx="9"/>
    <rect x="300" y="230" width="36" height="112" rx="9"/>
    <rect x="362" y="258" width="36" height="56" rx="9"/>
  </g>
  <rect x="238" y="188" width="36" height="196" rx="9" fill="{{ icon_mark }}"/>
</svg>
