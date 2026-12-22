#pragma once
#include "Convert.h"
#include "Show.h"
#include <memory>
#include <nlohmann/json.hpp>
#include <string>

namespace ssa
{
/// What the panel (a web page served only to this computer) can do with a plugin instance.
class PanelTarget
{
public:
	virtual ~PanelTarget()                                                          = default;
	virtual std::string PanelName()                                                 = 0;
	virtual nlohmann::json PanelStatus()                                            = 0;// playback, options, summary
	virtual void PanelCommand( const std::string& cmd, const nlohmann::json& value ) = 0;
	virtual void PanelOption( const std::string& key, const nlohmann::json& value ) = 0;
	virtual std::shared_ptr< Show > PanelShow()                                     = 0;
	virtual Converter::Job PanelJob()                                               = 0;
	virtual unsigned PanelRevision()                                                = 0;
	Converter converter;
};

int PanelRegister( PanelTarget* t );
void PanelUnregister( int id );// the last one stops the server
/// Starts the server when needed and returns the panel's address ("" = could not start).
std::string PanelUrl( int id );

/// Documents/SlideshowArena/Painel - Panel.html: the way in when no browser opens by itself.
void WritePanelShortcut( const std::string& url );

}// namespace ssa
