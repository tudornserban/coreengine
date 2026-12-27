@tool
extends EditorPlugin

# Intentionally does NOT register a global autoload singleton so games avoid
# colliding autoload names and can instantiate CoreWebHostBridge directly
# inside their own RunSessionBridge / GameHostBridge singleton.


func _enter_tree() -> void:
	pass


func _exit_tree() -> void:
	pass
