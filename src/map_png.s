.section .rodata.map_png, "a", %progbits

.macro embed_png symbol, path
.balign 4
.global \symbol
.type \symbol, %object
\symbol:
    .incbin "\path"
.Lend\@:
.size \symbol, .Lend\@ - \symbol

.balign 4
.global \symbol\()_size
.type \symbol\()_size, %object
\symbol\()_size:
    .word .Lend\@ - \symbol
.size \symbol\()_size, 4
.endm

embed_png bottom_background_png, pic/bottom-screen/background.png
embed_png map_detail_png, pic/bottom-screen/map.png
embed_png map_overview_png, pic/bottom-screen/overview.png
embed_png bottom_buttons_png, pic/bottom-screen/buttons.png
